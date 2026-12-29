/*
 * Copyright (C) 2026 The Phosh Developers
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "app-tray-background.h"

#define MONITOR_NAME  "org.freedesktop.background.Monitor"
#define MONITOR_PATH  "/org/freedesktop/background/monitor"

static const char *monitor_xml =
  "<node>"
  "  <interface name='" MONITOR_NAME "'>"
  "    <property name='BackgroundApps' type='aa{sv}' access='read'/>"
  "  </interface>"
  "</node>";


static GVariant *
get_property (GDBusConnection *connection,
              const char      *sender,
              const char      *object_path,
              const char      *interface_name,
              const char      *property_name,
              GError         **error,
              gpointer         data)
{
  GVariant **apps = data;

  return g_variant_ref (*apps);
}


static void
emit_properties_changed (GDBusConnection *connection, GVariant *apps, gboolean invalidate)
{
  GVariantBuilder changed;
  const char *invalidated[] = { "BackgroundApps", NULL };
  const char *none[] = { NULL };

  g_variant_builder_init (&changed, G_VARIANT_TYPE ("a{sv}"));
  if (!invalidate)
    g_variant_builder_add (&changed, "{sv}", "BackgroundApps", apps);

  g_dbus_connection_emit_signal (connection, NULL, MONITOR_PATH,
                                 "org.freedesktop.DBus.Properties", "PropertiesChanged",
                                 g_variant_new ("(sa{sv}^as)", MONITOR_NAME, &changed,
                                                invalidate ? invalidated : none),
                                 NULL);
}


static void
spin (guint ms)
{
  gint64 end = g_get_monotonic_time () + ms * 1000;

  while (g_get_monotonic_time () < end) {
    g_main_context_iteration (NULL, FALSE);
    g_usleep (200);
  }
}


/* Wait until @items has @n items */
static void
wait_for_n_items (GListModel *items, guint n)
{
  gint64 end = g_get_monotonic_time () + 5 * G_USEC_PER_SEC;

  while (g_list_model_get_n_items (items) != n) {
    g_assert_cmpint (g_get_monotonic_time (), <, end);
    g_main_context_iteration (NULL, FALSE);
    g_usleep (200);
  }
}


static void
wait_for_message (GListModel *items, guint i, const char *message)
{
  gint64 end = g_get_monotonic_time () + 5 * G_USEC_PER_SEC;

  while (TRUE) {
    g_autoptr (PhoshAppTrayBackgroundApp) app = g_list_model_get_item (items, i);

    if (app && g_strcmp0 (phosh_app_tray_background_app_get_message (app), message) == 0)
      return;

    g_assert_cmpint (g_get_monotonic_time (), <, end);
    g_main_context_iteration (NULL, FALSE);
    g_usleep (200);
  }
}


static void
on_items_changed (GListModel *items, guint position, guint removed, guint added, guint *count)
{
  (*count)++;
}


static void
test_background (void)
{
  g_autoptr (GTestDBus) bus = g_test_dbus_new (G_TEST_DBUS_NONE);
  g_autoptr (GDBusNodeInfo) info = g_dbus_node_info_new_for_xml (monitor_xml, NULL);
  g_autoptr (GDBusConnection) service = NULL;
  g_autoptr (PhoshAppTrayBackground) background = NULL;
  g_autoptr (PhoshAppTrayBackgroundApp) app = NULL;
  g_autoptr (GDesktopAppInfo) app_info = NULL;
  g_autoptr (GError) error = NULL;
  GVariant *apps;
  GListModel *items;
  guint changes = 0;
  guint id;

  g_test_dbus_up (bus);

  /* Without the portal there are no apps and the portal isn't started */
  background = phosh_app_tray_background_new ();
  items = phosh_app_tray_background_get_apps (background);
  g_signal_connect (items, "items-changed", G_CALLBACK (on_items_changed), &changes);
  spin (200);
  g_assert_cmpuint (g_list_model_get_n_items (items), ==, 0);

  /* Entries without usable app id or instance are skipped */
  apps = g_variant_ref_sink (g_variant_new_parsed (
    "[{'app_id': <'org.example.A'>, 'instance': <'1'>, 'message': <'Syncing'>},"
    " {'app_id': <'org.example.B'>, 'instance': <'2'>},"
    " {'app_id': <'nodots'>, 'instance': <'3'>},"
    " {'app_id': <'org.example.C'>, 'instance': <''>},"
    " {'instance': <'4'>}]"));
  service = g_dbus_connection_new_for_address_sync (g_test_dbus_get_bus_address (bus),
                                                    G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                                    G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION,
                                                    NULL, NULL, &error);
  g_assert_no_error (error);
  g_dbus_connection_register_object (service, MONITOR_PATH, info->interfaces[0],
                                     &(GDBusInterfaceVTable) { .get_property = get_property },
                                     &apps, NULL, &error);
  g_assert_no_error (error);

  /* The portal appears after the proxy was created */
  id = g_bus_own_name_on_connection (service, MONITOR_NAME, G_BUS_NAME_OWNER_FLAGS_NONE,
                                     NULL, NULL, NULL, NULL);
  wait_for_n_items (items, 2);
  app = g_list_model_get_item (items, 0);
  g_assert_cmpstr (phosh_app_tray_background_app_get_app_id (app), ==, "org.example.A");
  g_assert_cmpstr (phosh_app_tray_background_app_get_message (app), ==, "Syncing");
  g_clear_object (&app);
  app = g_list_model_get_item (items, 1);
  g_assert_cmpstr (phosh_app_tray_background_app_get_app_id (app), ==, "org.example.B");
  g_assert_cmpstr (phosh_app_tray_background_app_get_message (app), ==, "");
  /* There's no desktop file for the fake app */
  app_info = phosh_app_tray_background_app_dup_app_info (app);
  g_assert_null (app_info);
  g_clear_object (&app);

  /* An unchanged list doesn't touch the model */
  changes = 0;
  emit_properties_changed (service, apps, FALSE);
  spin (200);
  g_assert_cmpuint (changes, ==, 0);

  /* A new message does */
  g_variant_unref (apps);
  apps = g_variant_ref_sink (g_variant_new_parsed (
    "[{'app_id': <'org.example.A'>, 'instance': <'1'>, 'message': <'Done'>},"
    " {'app_id': <'org.example.B'>, 'instance': <'2'>}]"));
  emit_properties_changed (service, apps, FALSE);
  wait_for_message (items, 0, "Done");
  g_assert_cmpuint (changes, >, 0);
  g_assert_cmpuint (g_list_model_get_n_items (items), ==, 2);

  /* Multiple instances of an app are a single entry */
  changes = 0;
  g_variant_unref (apps);
  apps = g_variant_ref_sink (g_variant_new_parsed (
    "[{'app_id': <'org.example.A'>, 'instance': <'5'>},"
    " {'app_id': <'org.example.B'>, 'instance': <'2'>},"
    " {'app_id': <'org.example.A'>, 'instance': <'1'>, 'message': <'Done'>},"
    " {'app_id': <'org.example.A'>, 'instance': <'6'>}]"));
  emit_properties_changed (service, apps, FALSE);
  spin (200);
  g_assert_cmpuint (g_list_model_get_n_items (items), ==, 2);
  wait_for_message (items, 0, "Done");
  g_assert_cmpuint (changes, ==, 0);

  /* The portal only invalidates the property */
  g_variant_unref (apps);
  apps = g_variant_ref_sink (g_variant_new_parsed (
    "[{'app_id': <'org.example.B'>, 'instance': <'2'>, 'message': <'Hi'>}]"));
  emit_properties_changed (service, NULL, TRUE);
  wait_for_n_items (items, 1);
  wait_for_message (items, 0, "Hi");

  /* The portal goes away */
  g_bus_unown_name (id);
  g_dbus_connection_close_sync (service, NULL, &error);
  g_assert_no_error (error);
  wait_for_n_items (items, 0);

  g_variant_unref (apps);
  g_clear_object (&background);
  g_test_dbus_down (bus);
}


int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);
  g_test_add_func ("/phosh/app-tray/background", test_background);

  return g_test_run ();
}
