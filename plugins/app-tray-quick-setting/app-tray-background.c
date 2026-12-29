/*
 * Copyright (C) 2026 The Phosh Developers
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "app-tray-background.h"

#include <gmobile.h>

#define MONITOR_NAME  "org.freedesktop.background.Monitor"
#define MONITOR_PATH  "/org/freedesktop/background/monitor"
#define MONITOR_IFACE "org.freedesktop.background.Monitor"

/**
 * PhoshAppTrayBackgroundApp:
 *
 * An app running in the background
 */
struct _PhoshAppTrayBackgroundApp {
  GObject parent;

  char   *app_id;
  char   *message;
};

G_DEFINE_TYPE (PhoshAppTrayBackgroundApp, phosh_app_tray_background_app, G_TYPE_OBJECT)


static void
phosh_app_tray_background_app_finalize (GObject *object)
{
  PhoshAppTrayBackgroundApp *self = PHOSH_APP_TRAY_BACKGROUND_APP (object);

  g_clear_pointer (&self->app_id, g_free);
  g_clear_pointer (&self->message, g_free);

  G_OBJECT_CLASS (phosh_app_tray_background_app_parent_class)->finalize (object);
}


static void
phosh_app_tray_background_app_class_init (PhoshAppTrayBackgroundAppClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);

  object_class->finalize = phosh_app_tray_background_app_finalize;
}


static void
phosh_app_tray_background_app_init (PhoshAppTrayBackgroundApp *self)
{
}


static PhoshAppTrayBackgroundApp *
phosh_app_tray_background_app_new (const char *app_id, const char *message)
{
  PhoshAppTrayBackgroundApp *self = g_object_new (PHOSH_TYPE_APP_TRAY_BACKGROUND_APP, NULL);

  self->app_id = g_strdup (app_id);
  self->message = g_strdup (message);

  return self;
}


const char *
phosh_app_tray_background_app_get_app_id (PhoshAppTrayBackgroundApp *app)
{
  g_return_val_if_fail (PHOSH_IS_APP_TRAY_BACKGROUND_APP (app), NULL);

  return app->app_id;
}


const char *
phosh_app_tray_background_app_get_message (PhoshAppTrayBackgroundApp *app)
{
  g_return_val_if_fail (PHOSH_IS_APP_TRAY_BACKGROUND_APP (app), NULL);

  return app->message;
}

/**
 * phosh_app_tray_background_app_dup_app_info:
 * @app: the background app
 *
 * Get the background app's app info.
 *
 * Returns: (transfer full) (nullable): the app's info
 */
GDesktopAppInfo *
phosh_app_tray_background_app_dup_app_info (PhoshAppTrayBackgroundApp *app)
{
  g_autofree char *desktop_id = NULL;

  g_return_val_if_fail (PHOSH_IS_APP_TRAY_BACKGROUND_APP (app), NULL);

  desktop_id = g_strdup_printf ("%s.desktop", app->app_id);
  return g_desktop_app_info_new (desktop_id);
}

/**
 * PhoshAppTrayBackground:
 *
 * Background app monitor
 *
 * Tracks the apps xdg-desktop-portal considers to be running in the
 * background via the `BackgroundApps` property of
 * `org.freedesktop.background.Monitor`.
 */
struct _PhoshAppTrayBackground {
  GObject       parent;

  GDBusProxy   *proxy;
  GCancellable *cancel;
  GListStore   *apps;
};

G_DEFINE_TYPE (PhoshAppTrayBackground, phosh_app_tray_background, G_TYPE_OBJECT)


static PhoshAppTrayBackgroundApp *
find_app (GPtrArray *apps, const char *app_id)
{
  for (guint i = 0; i < apps->len; i++) {
    PhoshAppTrayBackgroundApp *app = g_ptr_array_index (apps, i);

    if (g_str_equal (app->app_id, app_id))
      return app;
  }

  return NULL;
}


/* Returns: (transfer full): The apps as #PhoshAppTrayBackgroundApp */
static GPtrArray *
parse_apps (GVariant *variant)
{
  GPtrArray *apps = g_ptr_array_new_with_free_func (g_object_unref);
  GVariant *entry = NULL; /* Owned by g_variant_iter_loop() */
  GVariantIter iter;

  if (variant == NULL || !g_variant_is_of_type (variant, G_VARIANT_TYPE ("aa{sv}")))
    return apps;

  g_variant_iter_init (&iter, variant);
  while (g_variant_iter_loop (&iter, "@a{sv}", &entry)) {
    const char *app_id = NULL;
    const char *instance = NULL;
    const char *message = "";
    PhoshAppTrayBackgroundApp *app;

    g_variant_lookup (entry, "app_id", "&s", &app_id);
    g_variant_lookup (entry, "instance", "&s", &instance);
    g_variant_lookup (entry, "message", "&s", &message);

    /* The app id is used to build a desktop file id */
    if (app_id == NULL || !g_application_id_is_valid (app_id) ||
        gm_str_is_null_or_empty (instance))
      continue;

    /* Dedup apps as we ever only activate by app-id anyway */
    app = find_app (apps, app_id);
    if (app == NULL)
      g_ptr_array_add (apps, phosh_app_tray_background_app_new (app_id, message));
    else if (gm_str_is_null_or_empty (app->message))
      g_set_str (&app->message, message);
  }

  return apps;
}


static gboolean
apps_equal (GListModel *old, GPtrArray *new)
{
  if (g_list_model_get_n_items (old) != new->len)
    return FALSE;

  for (guint i = 0; i < new->len; i++) {
    g_autoptr (PhoshAppTrayBackgroundApp) a = g_list_model_get_item (old, i);
    PhoshAppTrayBackgroundApp *b = g_ptr_array_index (new, i);

    if (g_strcmp0 (a->app_id, b->app_id) != 0 ||
        g_strcmp0 (a->message, b->message) != 0)
      return FALSE;
  }

  return TRUE;
}


static void
refresh (PhoshAppTrayBackground *self)
{
  g_autoptr (GVariant) variant = NULL;
  g_autoptr (GPtrArray) apps = NULL;

  /* No owner (no portal frontend or no Background backend) means no cached property */
  variant = g_dbus_proxy_get_cached_property (self->proxy, "BackgroundApps");
  apps = parse_apps (variant);

  /* The proxy reports the same list on owner changes and property changes */
  if (apps_equal (G_LIST_MODEL (self->apps), apps))
    return;

  g_list_store_splice (self->apps,
                       0,
                       g_list_model_get_n_items (G_LIST_MODEL (self->apps)),
                       apps->pdata,
                       apps->len);
}


static void
on_proxy_ready (GObject *source, GAsyncResult *result, gpointer data)
{
  g_autoptr (GError) err = NULL;
  PhoshAppTrayBackground *self;
  GDBusProxy *proxy;

  proxy = g_dbus_proxy_new_for_bus_finish (result, &err);
  if (proxy == NULL) {
    if (!g_error_matches (err, G_IO_ERROR, G_IO_ERROR_CANCELLED))
      g_warning ("Failed to create background monitor proxy: %s", err->message);
    return;
  }

  self = PHOSH_APP_TRAY_BACKGROUND (data);
  self->proxy = proxy;
  /* This also fires when the portal appears, vanishes or invalidates the property */
  g_signal_connect_object (self->proxy,
                           "g-properties-changed",
                           G_CALLBACK (refresh),
                           self,
                           G_CONNECT_SWAPPED);
  refresh (self);
}


static void
phosh_app_tray_background_dispose (GObject *object)
{
  PhoshAppTrayBackground *self = PHOSH_APP_TRAY_BACKGROUND (object);

  g_cancellable_cancel (self->cancel);
  g_clear_object (&self->cancel);
  g_clear_object (&self->proxy);
  g_clear_object (&self->apps);

  G_OBJECT_CLASS (phosh_app_tray_background_parent_class)->dispose (object);
}


static void
phosh_app_tray_background_class_init (PhoshAppTrayBackgroundClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);

  object_class->dispose = phosh_app_tray_background_dispose;
}


static void
phosh_app_tray_background_init (PhoshAppTrayBackground *self)
{
  self->apps = g_list_store_new (PHOSH_TYPE_APP_TRAY_BACKGROUND_APP);
  self->cancel = g_cancellable_new ();

  /* Don't start the portal just to list its apps */
  g_dbus_proxy_new_for_bus (G_BUS_TYPE_SESSION,
                            G_DBUS_PROXY_FLAGS_DO_NOT_AUTO_START |
                            G_DBUS_PROXY_FLAGS_GET_INVALIDATED_PROPERTIES,
                            NULL,
                            MONITOR_NAME,
                            MONITOR_PATH,
                            MONITOR_IFACE,
                            self->cancel,
                            on_proxy_ready,
                            self);
}


PhoshAppTrayBackground *
phosh_app_tray_background_new (void)
{
  return g_object_new (PHOSH_TYPE_APP_TRAY_BACKGROUND, NULL);
}

/**
 * phosh_app_tray_background_get_apps:
 * @self: the background apps
 *
 * Returns: (transfer none): The apps running in the background as #PhoshAppTrayBackgroundApp
 */
GListModel *
phosh_app_tray_background_get_apps (PhoshAppTrayBackground *self)
{
  g_return_val_if_fail (PHOSH_IS_APP_TRAY_BACKGROUND (self), NULL);

  return G_LIST_MODEL (self->apps);
}
