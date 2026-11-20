/*
 * Copyright (C) 2026 The Phosh Developers
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#define G_LOG_DOMAIN "phosh-dbus-name-watcher"

#include "dbus-name-watcher.h"

/**
 * PhoshDBusNameWatcher:
 *
 * Watches `org.freedesktop.DBus.NameOwnerChanged` on the session bus and
 * emits #PhoshDBusNameWatcher::name-owner-changed for every change.
 */

enum {
  SIGNAL_NAME_OWNER_CHANGED,
  N_SIGNALS
};
static guint signals[N_SIGNALS];

struct _PhoshDBusNameWatcher {
  GObject parent;

  GDBusConnection *connection;
  guint   subscription_id;
};
G_DEFINE_TYPE (PhoshDBusNameWatcher, phosh_dbus_name_watcher, G_TYPE_OBJECT)


static void
on_name_owner_changed (GDBusConnection *connection,
                       const char      *sender_name,
                       const char      *object_path,
                       const char      *interface_name,
                       const char      *signal_name,
                       GVariant        *parameters,
                       gpointer         data)
{
  PhoshDBusNameWatcher *self = PHOSH_DBUS_NAME_WATCHER (data);
  const char *name, *old_owner, *new_owner;

  g_variant_get (parameters, "(&s&s&s)", &name, &old_owner, &new_owner);
  g_signal_emit (self, signals[SIGNAL_NAME_OWNER_CHANGED], 0, name, old_owner, new_owner);
}


static void
on_bus_get_finished (GObject *source_object, GAsyncResult *res, gpointer data)
{
  g_autoptr (PhoshDBusNameWatcher) self = data;
  g_autoptr (GError) err = NULL;

  self->connection = g_bus_get_finish (res, &err);
  if (self->connection == NULL) {
    if (!g_error_matches (err, G_IO_ERROR, G_IO_ERROR_CANCELLED))
      g_warning ("Failed to connect to session bus: %s", err->message);
    return;
  }

  self->subscription_id =
    g_dbus_connection_signal_subscribe (self->connection,
                                        "org.freedesktop.DBus",
                                        "org.freedesktop.DBus",
                                        "NameOwnerChanged",
                                        "/org/freedesktop/DBus",
                                        NULL,
                                        G_DBUS_SIGNAL_FLAGS_NONE,
                                        on_name_owner_changed,
                                        self,
                                        NULL);
}


static void
phosh_dbus_name_watcher_dispose (GObject *object)
{
  PhoshDBusNameWatcher *self = PHOSH_DBUS_NAME_WATCHER (object);

  g_clear_dbus_signal_subscription (&self->subscription_id, self->connection);
  g_clear_object (&self->connection);

  G_OBJECT_CLASS (phosh_dbus_name_watcher_parent_class)->dispose (object);
}


static void
phosh_dbus_name_watcher_class_init (PhoshDBusNameWatcherClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);

  object_class->dispose = phosh_dbus_name_watcher_dispose;

  /**
   * PhoshDBusNameWatcher::name-owner-changed:
   * @self: the name watcher
   * @name: the bus name
   * @old_owner: the old owner
   * @new_owner: the new owner
   *
   * Emitted when the owner of @name changed.
   */
  signals[SIGNAL_NAME_OWNER_CHANGED] = g_signal_new ("name-owner-changed",
                                                     G_TYPE_FROM_CLASS (klass),
                                                     G_SIGNAL_RUN_LAST,
                                                     0, NULL, NULL, NULL,
                                                     G_TYPE_NONE,
                                                     3,
                                                     G_TYPE_STRING,
                                                     G_TYPE_STRING,
                                                     G_TYPE_STRING);
}


static void
phosh_dbus_name_watcher_init (PhoshDBusNameWatcher *self)
{
  g_bus_get (G_BUS_TYPE_SESSION, NULL, on_bus_get_finished, g_object_ref (self));
}

/**
 * phosh_dbus_name_watcher_get_default:
 *
 * Gets the name owner watcher singleton.
 *
 * Returns: (transfer none): The name owner watcher singleton
 */
PhoshDBusNameWatcher *
phosh_dbus_name_watcher_get_default (void)
{
  static PhoshDBusNameWatcher *instance;

  if (instance == NULL) {
    instance = g_object_new (PHOSH_TYPE_DBUS_NAME_WATCHER, NULL);
    g_object_add_weak_pointer (G_OBJECT (instance), (gpointer *) &instance);
  }

  return instance;
}
