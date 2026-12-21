/*
 * Copyright (C) 2026 The Phosh Developers
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "app-tray-sni.h"
#include "dbus-name-watcher.h"
#include "sni.h"

#define WATCHER "org.kde.StatusNotifierWatcher"


static gboolean
on_activate (SniImplStatusNotifierItem *item,
             GDBusMethodInvocation     *invocation,
             int                        x,
             int                        y,
             gboolean                  *activated)
{
  *activated = TRUE;
  sni_impl_status_notifier_item_complete_activate (item, invocation);
  return TRUE;
}


static void
on_watcher_ready (GDBusConnection *connection, const char *name, const char *owner, gpointer data)
{
  gboolean *ready = data;

  *ready = TRUE;
}


static void
register_item (GDBusConnection *connection, const char *path)
{
  g_dbus_connection_call (connection, WATCHER, "/StatusNotifierWatcher", WATCHER,
                          "RegisterStatusNotifierItem", g_variant_new ("(s)", path),
                          NULL, G_DBUS_CALL_FLAGS_NO_AUTO_START, -1, NULL, NULL, NULL);
}


static void
test_app_tray_sni (void)
{
  g_autoptr (GTestDBus) bus = g_test_dbus_new (G_TEST_DBUS_NONE);
  g_autoptr (GDBusConnection) client = NULL;
  g_autoptr (PhoshDBusNameWatcher) name_watcher = NULL;
  g_autoptr (PhoshAppTraySni) watcher = NULL;
  g_autoptr (PhoshAppTraySniItem) item = NULL;
  g_autoptr (SniImplStatusNotifierItem) service = NULL;
  g_autoptr (GdkPixbuf) icon = NULL;
  g_autoptr (GError) error = NULL;
  GListModel *items;
  GVariantBuilder builder;
  const guint8 expected[] = { 10, 20, 30, 128 };
  guint8 pixels[32 * 32 * 4] = { 128, 10, 20, 30 };
  gboolean activated = FALSE, ready = FALSE;
  guint watch_id;

  g_test_dbus_up (bus);
  name_watcher = phosh_dbus_name_watcher_get_default ();
  watcher = phosh_app_tray_sni_new ();
  items = phosh_app_tray_sni_get_items (watcher);
  client = g_dbus_connection_new_for_address_sync (g_test_dbus_get_bus_address (bus),
                                                   G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                                   G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION,
                                                   NULL, NULL, &error);
  g_assert_no_error (error);

  service = sni_impl_status_notifier_item_skeleton_new ();
  sni_impl_status_notifier_item_set_id (service, "test");
  sni_impl_status_notifier_item_set_title (service, "Tray test");
  g_signal_connect (service, "handle-activate", G_CALLBACK (on_activate), &activated);

  g_variant_builder_init (&builder, G_VARIANT_TYPE ("a(iiay)"));
  /* Skip the truncated 32px candidate even though its dimensions match. */
  g_variant_builder_add (&builder, "(ii@ay)", 32, 32,
                         g_variant_new_fixed_array (G_VARIANT_TYPE_BYTE, pixels, 4, 1));
  for (int size = 16; size <= 32; size += 16) {
    GVariant *data = g_variant_new_fixed_array (G_VARIANT_TYPE_BYTE, pixels, size * size * 4, 1);

    g_variant_builder_add (&builder, "(ii@ay)", size, size, data);
  }
  sni_impl_status_notifier_item_set_icon_pixmap (service, g_variant_builder_end (&builder));
  g_dbus_interface_skeleton_export (G_DBUS_INTERFACE_SKELETON (service), client, "/Item", &error);
  g_assert_no_error (error);

  watch_id = g_bus_watch_name_on_connection (client, WATCHER, G_BUS_NAME_WATCHER_FLAGS_NONE,
                                             on_watcher_ready, NULL, &ready, NULL);
  while (!ready)
    g_main_context_iteration (NULL, TRUE);
  g_bus_unwatch_name (watch_id);

  register_item (client, "/Missing");
  register_item (client, "/Item");
  register_item (client, "/Item");
  while (!g_list_model_get_n_items (items))
    g_main_context_iteration (NULL, TRUE);

  item = g_list_model_get_item (items, 0);
  g_assert_cmpstr (phosh_app_tray_sni_item_get_id (item), ==, "test");
  icon = phosh_app_tray_sni_item_get_icon_pixbuf (item);
  g_assert_nonnull (icon);
  g_assert_cmpint (gdk_pixbuf_get_width (icon), ==, 32);
  g_assert_cmpmem (gdk_pixbuf_get_pixels (icon), 4, expected, sizeof expected);

  sni_impl_status_notifier_item_set_title (service, "Updated");
  phosh_app_tray_sni_item_activate (item);
  while (!activated || g_strcmp0 (phosh_app_tray_sni_item_get_title (item), "Updated"))
    g_main_context_iteration (NULL, TRUE);
  g_assert_cmpuint (g_list_model_get_n_items (items), ==, 1);

  g_dbus_interface_skeleton_unexport (G_DBUS_INTERFACE_SKELETON (service));
  g_dbus_connection_close_sync (client, NULL, &error);
  g_assert_no_error (error);
  while (g_list_model_get_n_items (items))
    g_main_context_iteration (NULL, TRUE);

  g_clear_object (&item);
  g_clear_object (&watcher);
  g_clear_object (&name_watcher);
  g_test_dbus_down (bus);
}


int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);
  g_test_add_func ("/phosh/app-tray/sni", test_app_tray_sni);

  return g_test_run ();
}
