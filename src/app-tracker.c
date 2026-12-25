/*
 * Copyright (C) 2021 Purism SPC
 *               2022-2026 Phosh.mobi e.V.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Author: Guido Günther <agx@sigxcpu.org>
 */

#define G_LOG_DOMAIN "phosh-app-tracker"

#include "phosh-config.h"

#include "app-list-model.h"
#include "app-tracker.h"
#include "phosh-wayland.h"
#include "shell-priv.h"
#include "toplevel-manager.h"
#include "phosh-marshalers.h"
#include "util.h"

#include "gmobile.h"

#define GNOME_DESKTOP_USE_UNSTABLE_API
#include <libgnome-desktop/gnome-systemd.h>

#include <gtk/gtk.h>
#include <gio/gio.h>
#include <gio/gdesktopappinfo.h>

/* Startup timeout when we don't track the spawning process */
#define STARTUP_TIMEOUT 5
/* Startup timeout when we track the spawning process */
#define STARTUP_TRACKED_TIMEOUT (APP_TRACKER_MAX_INITIAL_TOPLEVEL_TIMEOUT * 0.9)
/* Startup timeout for debugging activation issues */
#define DEBUG_STARTUP_TIMEOUT 30

/**
 * PhoshAppTracker:
 *
 * Application state tracker
 *
 * Tracks the startup state of applications
 */

enum {
  APP_LAUNCH_STARTED,
  APP_LAUNCHED,
  APP_READY,
  APP_FAILED,
  APP_ACTIVATED,
  N_SIGNALS
};
static guint signals[N_SIGNALS];


/**
 * PhoshAppStateFlags:
 *
 * Application state based on startup id
 *
 * PHOSH_APP_TRACKER_STATE_FLAG_UNKNOWN: App state unknown
 * PHOSH_APP_TRACKER_STATE_FLAG_LAUNCH_STARTED: The app is about to be
 *     launched by us.
 * PHOSH_APP_TRACKER_STATE_FLAG_LAUNCHED: app was launched by us
 *     Gio told us it spawned the process
 * PHOSH_APP_TRACKER_STATE_FLAG_DBUS_LAUNCH: app launch seen on DBus via
 *     org.gtk.gio.DesktopAppInfo
 * PHOSH_APP_TRACKER_STATE_FLAG_WL_LAUNCH: Startup id sent by launcher seen.
 *     The compositor got notified by the launcher about the launchee's startup id.
 *     This happens via the xdg-activation or the GTK specific gtk_shell1 protocol.
 *     The compositor then notifies phosh via the phosh-private wayland protocol.
 * PHOSH_APP_TRACKER_STATE_FLAG_WL_STARTUP_ID: Startup id sent by launchee seen.
 *     The launchee is up and notified the compositor via it's startup id.
 *     This happens via the xdg-activation or the GTK specific gtk_shell1 protocol.
 *     The compositor then notifies phosh via the phosh-private wayland protocol.
 */
typedef enum {
  PHOSH_APP_TRACKER_STATE_FLAG_UNKNOWN         = 0,
  PHOSH_APP_TRACKER_STATE_FLAG_LAUNCH_STARTED  = (1 << 0),
  PHOSH_APP_TRACKER_STATE_FLAG_LAUNCHED        = (1 << 1),
  PHOSH_APP_TRACKER_STATE_FLAG_DBUS_LAUNCH     = (1 << 2),
  PHOSH_APP_TRACKER_STATE_FLAG_WL_LAUNCH       = (1 << 3),
  PHOSH_APP_TRACKER_STATE_FLAG_WL_STARTUP_ID   = (1 << 4),
} PhoshAppStateFlags;

typedef struct  {
  gint64   pid;
  PhoshAppStateFlags state;

  char    *startup_id;            /* (owned) */
  GDesktopAppInfo *info;          /* (owned) */
  PhoshAppTracker *tracker;       /* (unowned) */

  guint    name_owner_id;
  gboolean has_name_owner;

  struct {
    guint         dbus_id;
    gboolean      started;
    GRegex       *scope_regex;
    GDBusProxy   *unit_proxy;
    GCancellable *cancel;
  } flatpak;

  struct {
    guint id;
    guint waited;
    guint interval;
  } timeout;
} PhoshAppState;

struct _PhoshAppTracker {
  GObject          parent;

  GDBusConnection *session_bus;
  guint            dbus_id;
  guint            idle_id;
  struct phosh_private_startup_tracker *wl_tracker; /* PhoshPrivate wayland interface */
  GHashTable      *apps; /* key: startup-id, value: app-state */
  GCancellable    *cancel;
};
G_DEFINE_TYPE (PhoshAppTracker, phosh_app_tracker, G_TYPE_OBJECT)


static void
check_flatpak_state (PhoshAppState *state)
{
  g_autoptr (GVariant) value = NULL;
  const char *active, *app_id;

  g_return_if_fail (G_IS_DBUS_PROXY (state->flatpak.unit_proxy));

  value = g_dbus_proxy_get_cached_property (state->flatpak.unit_proxy, "ActiveState");
  if (value == NULL) {
    g_warning ("ActiveState not cached");
    return;
  }

  app_id = g_app_info_get_id (G_APP_INFO (state->info));
  active = g_variant_get_string (value, NULL);
  g_debug ("Flatpak %s is %s", app_id, active);

  if (g_strcmp0 (active, "active") && g_strcmp0 (active, "activating")) {
    g_warning ("Flatpak unit for %s no longer active", app_id);
    state->flatpak.started = FALSE;
  }
}


static gboolean
on_startup_timeout (gpointer data)
{
  PhoshAppState *state = data;

  g_return_val_if_fail (PHOSH_IS_APP_TRACKER (state->tracker), G_SOURCE_REMOVE);

  if (state->state & PHOSH_APP_TRACKER_STATE_FLAG_WL_STARTUP_ID) {
    g_warning ("Hit timeout for '%s' with startup id: '%s' although it's up",
               g_app_info_get_name (G_APP_INFO (state->info)),
               state->startup_id);
    state->timeout.id = 0;
    return G_SOURCE_REMOVE;
  }

  if (!g_hash_table_contains (state->tracker->apps, state->startup_id)) {
    g_warning ("No info for startup_id '%s' found", state->startup_id);
    state->timeout.id = 0;
    return G_SOURCE_REMOVE;
  }

  state->timeout.waited += state->timeout.interval;
  /* If we have a PID we can be more thorough */
  if (state->timeout.waited < STARTUP_TRACKED_TIMEOUT) {
    if (state->pid) {
      /* TODO: track pidfd on Linux*/
      if (!kill (state->pid, 0)) {
        g_debug ("Startup id: '%s' has PID, waited %us, giving it more "
                 "time to start",
                 state->startup_id, state->timeout.waited);
        return G_SOURCE_CONTINUE;
      } else {
        /* PID is gone. As this might be a fork give it one more
         * iteration to bring up a toplevel */
        state->timeout.waited = STARTUP_TRACKED_TIMEOUT;
        return G_SOURCE_CONTINUE;
      }
    } else if (state->has_name_owner) {
      g_debug ("Startup id: '%s' owns dbus name, waited %us, giving it more "
               "time to start",
               state->startup_id, state->timeout.waited);
      return G_SOURCE_CONTINUE;
    } else if (state->flatpak.started) {
      g_debug ("Startup id: '%s' is flatpak, waited %us, giving it more "
               "time to start",
               state->startup_id, state->timeout.waited);
      /* Recheck state */
      check_flatpak_state (state);
      return G_SOURCE_CONTINUE;
    }
  }

  /* We got a "launched" signal but the compositor never reported the app as up */
  g_warning ("Startup of app '%s' with startup id: '%s' timed out",
             g_app_info_get_name (G_APP_INFO (state->info)),
             state->startup_id);

  g_signal_emit (state->tracker, signals[APP_FAILED], 0, state->info, state->startup_id);
  g_hash_table_remove (state->tracker->apps, state->startup_id);

  return G_SOURCE_REMOVE;
}


static void
on_name_appeared (GDBusConnection *connection,
                  const char      *sender_name,
                  const char      *object_path,
                  const char      *interface_name,
                  const char      *signal_name,
                  GVariant        *parameters,
                  gpointer         user_data)
{
  PhoshAppState *state = user_data;
  const char *name, *old_owner, *new_owner, *app_id;

  g_variant_get (parameters, "(&s&s&s)", &name, &old_owner, &new_owner);

  app_id = g_app_info_get_id (G_APP_INFO (state->info));

  if (old_owner[0] == '\0' && new_owner[0] != '\0') {
    g_debug ("%s: Got new owner '%s' for '%s'", app_id, new_owner, name);
    state->has_name_owner = TRUE;
  } else if (old_owner[0] != '\0' && new_owner[0] == '\0') {
    g_debug ("%s: Lost name owner '%s' for '%s'", app_id, old_owner, name);
    state->has_name_owner = FALSE;
  }
}


static void
on_get_unit_proxy_ready (GObject *source_object, GAsyncResult *res, gpointer user_data)
{
  PhoshAppState *state;
  GDBusProxy *proxy;
  g_autoptr (GVariant) value = NULL;
  g_autoptr (GError) err = NULL;

  proxy = g_dbus_proxy_new_finish (res, &err);
  if (proxy == NULL) {
    phosh_async_error_warn (err, "Failed to get flatpak scope proxy");
    return;
  }

  state = user_data;
  state->flatpak.unit_proxy = proxy;
  check_flatpak_state (state);
}


static void
on_get_unit_ready (GObject *source_object, GAsyncResult *res, gpointer user_data)
{
  g_autoptr (GVariant) value = NULL;
  g_autoptr (GError) err = NULL;
  g_autofree char *unit_path = NULL;
  PhoshAppState *state;

  value = g_dbus_connection_call_finish (G_DBUS_CONNECTION (source_object), res, &err);
  if (value == NULL) {
    phosh_async_error_warn (err, "Failed to get unit path");
    return;
  }

  g_variant_get (value,"(o)", &unit_path);
  g_return_if_fail (unit_path != NULL);

  state = user_data;
  g_dbus_proxy_new (state->tracker->session_bus,
                    G_DBUS_PROXY_FLAGS_NONE,
                    NULL,
                    "org.freedesktop.systemd1",
                    unit_path,
                    "org.freedesktop.systemd1.Unit",
                    state->flatpak.cancel,
                    on_get_unit_proxy_ready,
                    state);
}


static void
on_systemd_job_removed (GDBusConnection *connection,
                        const char      *sender_name,
                        const char      *object_path,
                        const char      *interface_name,
                        const char      *signal_name,
                        GVariant        *parameters,
                        gpointer         user_data)
{
  PhoshAppState *state = user_data;
  const char *unit, *result, *app_id;

  g_variant_get (parameters, "(uo&s&s)", NULL, NULL, &unit, &result);

  if (!g_regex_match (state->flatpak.scope_regex, unit, 0, NULL))
    return;

  if (g_strcmp0 (result, "done"))
    return;

  app_id = g_app_info_get_id (G_APP_INFO (state->info));
  g_debug ("Found flatpak scope '%s' for %s\n", unit, app_id);
  state->flatpak.started = TRUE;

  g_return_if_fail (state->flatpak.dbus_id);
  g_clear_dbus_signal_subscription (&state->flatpak.dbus_id, state->tracker->session_bus);

  state->flatpak.cancel = g_cancellable_new ();
  g_dbus_connection_call (state->tracker->session_bus,
                          "org.freedesktop.systemd1",
                          "/org/freedesktop/systemd1",
                          "org.freedesktop.systemd1.Manager",
                          "GetUnit",
                          g_variant_new ("(s)", unit),
                          G_VARIANT_TYPE ("(o)"),
                          G_DBUS_CALL_FLAGS_NONE,
                          -1,
                          state->flatpak.cancel,
                          on_get_unit_ready,
                          state);
}


static PhoshAppState *
phosh_app_state_new (GDesktopAppInfo   *info,
                     const char        *startup_id,
                     gint64             pid,
                     PhoshAppStateFlags flags,
                     PhoshAppTracker   *tracker)
{
  PhoshAppState *state = g_new0 (PhoshAppState, 1);
  guint timeout = STARTUP_TIMEOUT;
  g_autofree char *flatpak_id = NULL;
  const char *desktop_id;

  if (G_UNLIKELY (phosh_shell_get_debug_flags () & PHOSH_SHELL_DEBUG_APP_ACTIVATION))
    timeout = DEBUG_STARTUP_TIMEOUT;

  state->startup_id = g_strdup (startup_id);
  state->pid = pid;
  state->state = flags;
  state->info = g_object_ref (info);
  state->tracker = tracker;
  state->timeout.id = g_timeout_add_seconds (timeout, on_startup_timeout, state);
  state->timeout.interval = timeout;
  g_source_set_name_by_id (state->timeout.id, "[phosh] state timeout");

  g_debug ("Pid %" G_GINT64_FORMAT ", '%s', startup-id: %s got state %d",
           state->pid,
           g_app_info_get_name (G_APP_INFO (info)),
           state->startup_id,
           state->state);

  desktop_id = g_app_info_get_id (G_APP_INFO (info));
  flatpak_id = g_desktop_app_info_get_string (info, "X-Flatpak");

  if (desktop_id && !gm_str_is_null_or_empty (flatpak_id)) {
    g_autofree char *app_id = phosh_strip_suffix_from_app_id (desktop_id);
    g_autofree char *match = g_strdup_printf ("app-flatpak-%s-[0-9]+\\.scope", app_id);

    state->flatpak.scope_regex = g_regex_new (match, G_REGEX_DEFAULT, G_REGEX_MATCH_DEFAULT, NULL);
    state->flatpak.dbus_id = g_dbus_connection_signal_subscribe (tracker->session_bus,
                                                                 NULL,
                                                                 "org.freedesktop.systemd1.Manager",
                                                                 "JobRemoved",
                                                                 "/org/freedesktop/systemd1",
                                                                 NULL,
                                                                 G_DBUS_SIGNAL_FLAGS_NONE,
                                                                 on_systemd_job_removed,
                                                                 state,
                                                                 NULL);
  } else if (desktop_id && g_desktop_app_info_get_boolean (info, "DBusActivatable")) {
    /* For DBus activatable apps we track the bus name too */
    g_autofree char *app_id = phosh_strip_suffix_from_app_id (desktop_id);

    state->name_owner_id = g_dbus_connection_signal_subscribe (tracker->session_bus,
                                                               "org.freedesktop.DBus",
                                                               "org.freedesktop.DBus",
                                                               "NameOwnerChanged",
                                                               "/org/freedesktop/DBus",
                                                               app_id,
                                                               G_DBUS_SIGNAL_FLAGS_NONE,
                                                               on_name_appeared,
                                                               state,
                                                               NULL);
  }

  return state;
}


static void
phosh_app_state_free (PhoshAppState *state)
{
  g_clear_dbus_signal_subscription (&state->name_owner_id, state->tracker->session_bus);
  g_clear_dbus_signal_subscription (&state->flatpak.dbus_id, state->tracker->session_bus);

  g_clear_pointer (&state->flatpak.scope_regex, g_regex_unref);
  g_cancellable_cancel (state->flatpak.cancel);
  g_clear_object (&state->flatpak.cancel);
  g_clear_object (&state->flatpak.unit_proxy);

  g_clear_handle_id (&state->timeout.id, g_source_remove);
  g_object_unref (state->info);
  g_free (state->startup_id);

  g_free (state);
}


static PhoshAppState*
update_app_state (PhoshAppTracker   *self,
                  const char        *startup_id,
                  PhoshAppStateFlags flags,
                  gint64             pid)

{
  PhoshAppState *state;

  state = g_hash_table_lookup (self->apps, startup_id);
  g_return_val_if_fail (state, NULL);

  /* Changing pid is not allowed */
  if (state->pid && pid && state->pid != pid)
    g_warning ("Ignoring pid change %" G_GINT64_FORMAT " to %" G_GINT64_FORMAT, state->pid, pid);
  else if (pid)
    state->pid = pid;

  g_debug ("Pid %" G_GINT64_FORMAT ", startup-id: %s got state %d",
           state->pid,
           state->startup_id,
           flags);

  state->state |= flags;

  return state;
}


static void
startup_tracker_handle_launched (void                                 *data,
                                 struct phosh_private_startup_tracker *startup_tracker,
                                 const char                           *startup_id,
                                 unsigned int                          protocol,
                                 unsigned int                          flags)
{
  PhoshAppState *state;
  PhoshAppTracker *self = PHOSH_APP_TRACKER (data);

  g_debug ("%s %s %d", __func__, startup_id, protocol);
  g_return_if_fail (PHOSH_IS_APP_TRACKER (self));
  g_return_if_fail (startup_id != NULL);

  state = g_hash_table_lookup (self->apps, startup_id);
  /* The compositor notified us about a startup-id we didn't know about yet */
  if (!state) {
    g_warning ("No info for startup_id '%s' found", startup_id);
    return;
  }

  update_app_state (self, startup_id, PHOSH_APP_TRACKER_STATE_FLAG_WL_LAUNCH, 0);
}


static char *
lookup_startup_id (PhoshAppTracker *self, const char *startup_id, unsigned int protocol)
{
  g_autofree char *unquoted = NULL;

  if (g_hash_table_lookup (self->apps, startup_id))
    return g_strdup (startup_id);

  if (protocol != PHOSH_PRIVATE_STARTUP_TRACKER_PROTOCOL_X11)
    return NULL;

  /* Need something between the quotes */
  if (strlen (startup_id) < 3)
    return NULL;

  if (!g_str_has_prefix (startup_id, "\"") || !g_str_has_suffix (startup_id, "\""))
    return NULL;

  unquoted = g_strndup (&startup_id[1], strlen (startup_id) - 2);
  g_debug ("Client sent quoted startup id '%s', trying unqouted '%s'", startup_id, unquoted);
  if (g_hash_table_lookup (self->apps, unquoted))
    return g_steal_pointer (&unquoted);

  return NULL;
}


static void
startup_tracker_handle_startup_id (void                                 *data,
                                   struct phosh_private_startup_tracker *startup_tracker,
                                   const char                           *orig_startup_id,
                                   unsigned int                          protocol,
                                   unsigned int                          flags)

{
  PhoshAppState *state;
  PhoshAppTracker *self = PHOSH_APP_TRACKER (data);
  g_autofree char *startup_id = NULL;

  g_debug ("%s %s %d", __func__, startup_id, protocol);
  g_return_if_fail (PHOSH_IS_APP_TRACKER (self));
  g_return_if_fail (orig_startup_id != NULL);

  startup_id = lookup_startup_id (self, orig_startup_id, protocol);
  if (startup_id == NULL) {
    g_debug ("No info for startup_id '%s' found", orig_startup_id);
    return;
  }

  state = g_hash_table_lookup (self->apps, startup_id);
  /* Apps often reuse the the startup_id for multiple windows */
  if (!state) {
    g_debug ("No info for startup_id '%s' found", startup_id);
    return;
  }

  update_app_state (self, startup_id, PHOSH_APP_TRACKER_STATE_FLAG_WL_STARTUP_ID, 0);
  g_signal_emit (self, signals[APP_READY], 0, state->info, startup_id);

  /* Startup sequence done */
  g_hash_table_remove (self->apps, startup_id);
}


static const struct phosh_private_startup_tracker_listener startup_tracker_listener = {
  .startup_id = startup_tracker_handle_startup_id,
  .launched = startup_tracker_handle_launched,
};


static void
on_app_launch_started (PhoshAppTracker   *self,
                       GDesktopAppInfo   *info,
                       GVariant          *platform_data,
                       GAppLaunchContext *context)
{
  g_autofree char *startup_id = NULL;
  PhoshAppState *state;

  g_return_if_fail (G_IS_DESKTOP_APP_INFO (info));
  /*
   * We can't do anything useful if the compositor doesn't send events
   * so make sure the user is aware.
   */
  g_return_if_fail (self->wl_tracker);

  /* Application doesn't handle startup notifications */
  if (!g_desktop_app_info_get_boolean (info, "StartupNotify"))
    return;

  /* Launched via spawn */
  g_variant_lookup (platform_data, "startup-notification-id", "s", &startup_id);

  /* No startup_id for e.g. Qt apps */
  if (!startup_id) {
    g_debug ("No startup_id for %s", g_app_info_get_id (G_APP_INFO (info)));
    return;
  }

  g_return_if_fail (startup_id);
  /* If we saw the startup-id already, something is wrong */
  g_return_if_fail (!g_hash_table_contains (self->apps, startup_id));

  state = phosh_app_state_new (info, startup_id, 0,
                               PHOSH_APP_TRACKER_STATE_FLAG_LAUNCH_STARTED,
                               self);
  g_hash_table_insert (self->apps, g_steal_pointer (&startup_id), state);

  g_debug ("Launch started for app '%s' with startup id: '%s'",
           g_app_info_get_name (G_APP_INFO (info)),
           state->startup_id);

  g_signal_emit (self, signals[APP_LAUNCH_STARTED],
                 g_quark_from_static_string ("self"),
                 info,
                 state->startup_id);
}


static void
on_start_systemd_scope_done (GObject *source_object, GAsyncResult *res, gpointer user_data)
{
  gboolean success;
  g_autoptr (GError) err = NULL;
  g_autofree char * app_id = user_data;

  success = gnome_start_systemd_scope_finish (res, &err);
  if (!success) {
    g_warning ("Failed move '%s' to transient systemd unit: %s", app_id, err->message);
    return;
  }

  g_debug ("Moved '%s' to transient systemd unit", app_id);
}


static void
on_app_launched (PhoshAppTracker   *self,
                 GDesktopAppInfo   *info,
                 GVariant          *platform_data,
                 GAppLaunchContext *context)
{
  g_autofree char *startup_id = NULL;
  const char *app_id;
  PhoshAppState *state;
  gint32 pid;

  g_return_if_fail (G_IS_DESKTOP_APP_INFO (info));

  /* Launched via spawn */
  g_variant_lookup (platform_data, "startup-notification-id", "s", &startup_id);
  g_variant_lookup (platform_data, "pid", "i", &pid);
  app_id = g_app_info_get_id (G_APP_INFO (info));

  /* Application doesn't handle startup notifications */
  if (!g_desktop_app_info_get_boolean (info, "StartupNotify"))
    goto out;

  /* No startup_id for e.g. Qt apps */
  if (!startup_id) {
    g_debug ("No startup_id for %s", app_id);
    goto out;
  }

  g_debug ("Launched app '%s' with startup id: '%s'",
           g_app_info_get_name (G_APP_INFO (info)),
           startup_id);

  state = update_app_state (self, startup_id, PHOSH_APP_TRACKER_STATE_FLAG_LAUNCHED, pid);
  if (!state)
    goto out;

  g_signal_emit (self, signals[APP_LAUNCHED],
                 g_quark_from_static_string ("self"),
                 info,
                 state->startup_id);
 out:
  if (pid && app_id) {
    gnome_start_systemd_scope (app_id,
                               pid,
                               "Application launched by phosh",
                               self->session_bus,
                               self->cancel,
                               on_start_systemd_scope_done,
                               g_strdup (app_id));
  }

  g_object_unref (context);
}

static void
on_app_launch_failed (PhoshAppTracker   *self,
                      char              *startup_id,
                      GAppLaunchContext *context)
{
  PhoshAppState *state;

  g_return_if_fail (PHOSH_IS_APP_TRACKER (self));
  g_return_if_fail (startup_id != NULL);

  state = g_hash_table_lookup (self->apps, startup_id);
  if (!state) {
    g_debug ("No info for startup_id '%s' found", startup_id);
    goto out;
  }

  g_warning ("Failed to launch app '%s' with startup id: '%s'",
             g_app_info_get_name (G_APP_INFO (state->info)),
             state->startup_id);

  g_signal_emit (self, signals[APP_FAILED], 0, state->info, startup_id);

  g_hash_table_remove (self->apps, startup_id);
 out:
  g_object_unref (context);
}


static void
on_dbus_app_launched (GDBusConnection *connection,
                      const char      *sender_name,
                      const char      *object_path,
                      const char      *interface_name,
                      const char      *signal_name,
                      GVariant        *parameters,
                      gpointer         data)
{
  gint64 pid;
  PhoshAppTracker *self = PHOSH_APP_TRACKER (data);
  g_autoptr (GVariant) var_dict = NULL, var_desktop_file = NULL;
  g_autofree char *startup_id = NULL;
  const char *desktop_file = NULL;
  g_auto (GVariantDict) dict = G_VARIANT_DICT_INIT (NULL);

  g_return_if_fail (PHOSH_IS_APP_TRACKER (self));
  /*
   * We can't do anything useful if the compositor doesn't send events
   * so make sure the user is aware.
   */
  g_return_if_fail (self->wl_tracker);

  g_variant_get (parameters, "(@aysxas@a{sv})", &var_desktop_file, NULL, &pid, NULL, &var_dict);

  desktop_file = g_variant_get_bytestring (var_desktop_file);

  if (desktop_file == NULL || *desktop_file == '\0')
    return;

  g_variant_dict_init (&dict, var_dict);
  g_variant_dict_lookup (&dict, "startup-id", "s", &startup_id);

  if (!startup_id)
    return;

  if (g_hash_table_contains (self->apps, startup_id)) {
    /* App already known, likely launched by us */
    g_debug ("'%s' (%s) already known", startup_id, desktop_file);
    update_app_state (self, startup_id, PHOSH_APP_TRACKER_STATE_FLAG_DBUS_LAUNCH, 0);
  } else {
    GDesktopAppInfo *info;
    PhoshAppState *state;
    g_autofree char *app_id = g_path_get_basename (desktop_file);

    info = g_desktop_app_info_new (app_id);
    if (!info) {
      g_debug ("No desktop file for '%s'", app_id);
      return;
    }

    g_debug ("DBus launch %s startup-id %s", desktop_file, startup_id);
    state = phosh_app_state_new (info, startup_id, pid,
                                 PHOSH_APP_TRACKER_STATE_FLAG_DBUS_LAUNCH,
                                 self);
    g_hash_table_insert (self->apps, g_steal_pointer (&startup_id), state);

    /* There's no "Launch-started" on DBus. We fake it here so upper layers don't
       need to worry about the details */
    g_signal_emit (self, signals[APP_LAUNCH_STARTED],
                   g_quark_from_static_string ("gio-dbus"),
                   info,
                   state->startup_id);

    g_signal_emit (self, signals[APP_LAUNCHED],
                   g_quark_from_static_string ("gio-dbus"),
                   info,
                   state->startup_id);

  }
}


static void
on_bus_get_finished (GObject *source_object, GAsyncResult *res, gpointer data)
{
  PhoshAppTracker *self;
  g_autoptr (GError) err = NULL;
  GDBusConnection *session_bus;

  session_bus = g_bus_get_finish (res, &err);
  if (!session_bus) {
    phosh_async_error_warn (err, "Failed to attach to session bus");
    return;
  }
  self = PHOSH_APP_TRACKER (data);
  self->session_bus = session_bus;

  /* Listen for spawned apps */
  self->dbus_id = g_dbus_connection_signal_subscribe (self->session_bus,
                                                      NULL,
                                                      "org.gtk.gio.DesktopAppInfo",
                                                      "Launched",
                                                      "/org/gtk/gio/DesktopAppInfo",
                                                      NULL,
                                                      G_DBUS_SIGNAL_FLAGS_NONE,
                                                      on_dbus_app_launched,
                                                      self, NULL);
}


static gboolean
on_idle (PhoshAppTracker *self)
{
  g_bus_get (G_BUS_TYPE_SESSION, self->cancel, on_bus_get_finished, self);

  self->idle_id = 0;
  return G_SOURCE_REMOVE;
}


static void
phosh_app_tracker_finalize (GObject *object)
{
  PhoshAppTracker *self = PHOSH_APP_TRACKER (object);

  g_cancellable_cancel (self->cancel);
  g_clear_object (&self->cancel);

  g_clear_pointer (&self->apps, g_hash_table_destroy);
  g_clear_pointer (&self->wl_tracker, phosh_private_startup_tracker_destroy);

  g_clear_handle_id (&self->idle_id, g_source_remove);
  g_clear_dbus_signal_subscription (&self->dbus_id, self->session_bus);
  g_clear_object (&self->session_bus);

  G_OBJECT_CLASS (phosh_app_tracker_parent_class)->finalize (object);
}


static void
phosh_app_tracker_class_init (PhoshAppTrackerClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);

  object_class->finalize = phosh_app_tracker_finalize;

  /**
   * PhoshAppTracker::app-launch-started:
   * @self: The app-tracker instance
   * @app_info: The `GAppInfo` of the launched application
   * @app_id: The startup-id of the launched application
   *
   * The app is about to be launched by the shell or external process. This
   * is guaranteed to be followed by at least one PhoshAppTracker:app-launched or
   * PhoshAppTracker:app-failed signal.
   */
  signals[APP_LAUNCH_STARTED] = g_signal_new ("app-launch-started",
                                              G_TYPE_FROM_CLASS (klass),
                                              G_SIGNAL_RUN_LAST | G_SIGNAL_DETAILED,
                                              0, NULL, NULL,
                                              _phosh_marshal_VOID__OBJECT_STRING,
                                              G_TYPE_NONE,
                                              2,
                                              G_TYPE_APP_INFO,
                                              G_TYPE_STRING);
  g_signal_set_va_marshaller (signals[APP_LAUNCH_STARTED],
                              G_TYPE_FROM_CLASS (klass),
                              _phosh_marshal_VOID__OBJECT_STRINGv);


  /**
   * PhoshAppTracker::app-launched:
   * @self: The app-tracker instance
   * @app_info: The `GAppInfo` of the launched application
   * @app_id: The startup-id of the launched application
   *
   * The app got spawned or DBus activated. This is guaranteed to be followed
   * by a PhoshAppTracker:app-ready or PhoshAppTracker:app-failed signal.
   */
  signals[APP_LAUNCHED] = g_signal_new ("app-launched",
                                        G_TYPE_FROM_CLASS (klass),
                                        G_SIGNAL_RUN_LAST | G_SIGNAL_DETAILED,
                                        0, NULL, NULL,
                                        _phosh_marshal_VOID__OBJECT_STRING,
                                        G_TYPE_NONE,
                                        2,
                                        G_TYPE_APP_INFO,
                                        G_TYPE_STRING);
  g_signal_set_va_marshaller (signals[APP_LAUNCHED],
                              G_TYPE_FROM_CLASS (klass),
                              _phosh_marshal_VOID__OBJECT_STRINGv);
  /**
   * PhoshAppTracker::app-ready:
   * @self: The app-tracker instance
   * @app_info: The `GAppInfo` of the ready application
   * @app_id: The startup-id of the ready application
   *
   * The app is ready to be used by the user
   */
  signals[APP_READY] = g_signal_new ("app-ready",
                                     G_TYPE_FROM_CLASS (klass),
                                     G_SIGNAL_RUN_LAST,
                                     0, NULL, NULL,
                                     _phosh_marshal_VOID__OBJECT_STRING,
                                     G_TYPE_NONE,
                                     2,
                                     G_TYPE_APP_INFO,
                                     G_TYPE_STRING);
  g_signal_set_va_marshaller (signals[APP_READY],
                              G_TYPE_FROM_CLASS (klass),
                              _phosh_marshal_VOID__OBJECT_STRINGv);
  /**
   * PhoshAppTracker::app-failed:
   * @self: The app-tracker instance
   * @app_info: The `GAppInfo` of the application that failed to launch
   * @app_id: The startup-id of the application that failed to launch
   *
   * The app failed to launch.
   */
  signals[APP_FAILED] = g_signal_new ("app-failed",
                                      G_TYPE_FROM_CLASS (klass),
                                      G_SIGNAL_RUN_LAST,
                                      0, NULL, NULL,
                                      _phosh_marshal_VOID__OBJECT_STRING,
                                      G_TYPE_NONE,
                                      2,
                                      G_TYPE_APP_INFO,
                                      G_TYPE_STRING);
  g_signal_set_va_marshaller (signals[APP_FAILED],
                              G_TYPE_FROM_CLASS (klass),
                              _phosh_marshal_VOID__OBJECT_STRINGv);
  /**
   * PhoshAppTracker::app-activated:
   * @self: The app-tracker instance
   * @app_info: The `GAppInfo` of the activated application
   *
   * An already running app was activated.
   */
  signals[APP_ACTIVATED] = g_signal_new ("app-activated",
                                         G_TYPE_FROM_CLASS (klass),
                                         G_SIGNAL_RUN_LAST,
                                         0, NULL, NULL, NULL,
                                         G_TYPE_NONE,
                                         1,
                                         G_TYPE_APP_INFO);
}


static void
phosh_app_tracker_init (PhoshAppTracker *self)
{
  PhoshWayland *wl = phosh_wayland_get_default ();
  struct phosh_private *phosh_private = phosh_wayland_get_phosh_private (wl);

  self->cancel = g_cancellable_new ();
  self->apps = g_hash_table_new_full (g_str_hash,
                                      g_str_equal,
                                      g_free,
                                      (GDestroyNotify) phosh_app_state_free);
  self->idle_id = g_idle_add ((GSourceFunc)on_idle, self);
  g_source_set_name_by_id (self->idle_id, "[PhoshAppTracker] idle");

  if ((self->wl_tracker = phosh_private_get_startup_tracker (phosh_private)) == NULL) {
    g_critical ("Failed to retrieve startup tracker from wayland interface");
    return;
  }

  phosh_private_startup_tracker_add_listener (self->wl_tracker, &startup_tracker_listener, self);
}


PhoshAppTracker *
phosh_app_tracker_new (void)
{
  return PHOSH_APP_TRACKER (g_object_new (PHOSH_TYPE_APP_TRACKER, NULL));
}

/**
 * phosh_app_tracker_launch_app_info:
 * @self: The app tracker
 * @info: The info of the app to launch
 *
 * Launch the application with the given info. If the app is already its toplevel will
 * only be moved to the top of the stack.
 *
 * Returns: `TRUE` if app was launched, `FALSE` if it was already running
 */
gboolean
phosh_app_tracker_launch_app_info (PhoshAppTracker *self, GAppInfo *info)
{
  g_autoptr (GdkAppLaunchContext) context = NULL;
  g_autoptr (GError) error = NULL;
  PhoshShell *shell = phosh_shell_get_default ();
  PhoshToplevelManager *toplevel_manager = phosh_shell_get_toplevel_manager (shell);
  g_autofree char *app_id = NULL, *exec = NULL;
  gboolean success;

  app_id = phosh_strip_suffix_from_app_id (g_app_info_get_id (G_APP_INFO (info)));
  g_debug ("Launching '%s'", app_id);

  for (guint i = 0; i < phosh_toplevel_manager_get_num_toplevels (toplevel_manager); i++) {
    PhoshToplevel *toplevel = phosh_toplevel_manager_get_toplevel (toplevel_manager, i);
    const char *window_id = phosh_toplevel_get_app_id (toplevel);
    g_autoptr (GDesktopAppInfo) toplevel_info = phosh_get_desktop_app_info_for_app_id (window_id);
    if (toplevel_info && g_app_info_equal (G_APP_INFO (toplevel_info), G_APP_INFO (info))) {
      /* activate the first matching window for now, since we don't have toplevels sorted by last-focus yet */
      phosh_toplevel_activate (toplevel, phosh_wayland_get_wl_seat (phosh_wayland_get_default ()));
      g_signal_emit (self, signals[APP_ACTIVATED], 0, info);
      return FALSE;
    }
  }

  context = gdk_display_get_app_launch_context (gdk_display_get_default ());
  g_object_ref (context);

  g_signal_connect_swapped (G_APP_LAUNCH_CONTEXT (context),
                            "launch-started",
                            G_CALLBACK (on_app_launch_started),
                            self);
  g_signal_connect_swapped (G_APP_LAUNCH_CONTEXT (context),
                            "launched",
                            G_CALLBACK (on_app_launched),
                            self);
  g_signal_connect_swapped (G_APP_LAUNCH_CONTEXT (context),
                            "launch-failed",
                            G_CALLBACK (on_app_launch_failed),
                            self);

  exec = g_desktop_app_info_get_string (G_DESKTOP_APP_INFO (info), "Exec");
  if (exec)
    phosh_app_list_model_add_exec (phosh_app_list_model_get_default (), exec, info);

  success = g_desktop_app_info_launch_uris_as_manager (G_DESKTOP_APP_INFO (info),
                                                       NULL,
                                                       G_APP_LAUNCH_CONTEXT (context),
                                                       G_SPAWN_SEARCH_PATH,
                                                       NULL, NULL,
                                                       NULL, NULL,
                                                       &error);
  if (!success) {
    g_critical ("Failed to launch app %s: %s",
                g_app_info_get_id (info),
                error->message);
    return FALSE;
  }
  return TRUE;
}
