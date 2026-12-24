/*
 * Copyright (C) 2024 Tether Operations Limited
 *               2026 Phosh.mobi e.V.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Author: Arun Mani J <arunmani@peartree.to>
 */

#include "app-grid-folder-button.h"
#include "folder-info.h"


static PhoshFolderInfo *
create_dummy_folder_info (void)
{
  g_autoptr (GSettings) settings;
  PhoshFolderInfo *folder_info;

  settings = g_settings_new_with_path ("org.gnome.desktop.app-folders.folder",
                                       "/org/gnome/desktop/app-folders/folders/foo/");
  g_settings_set_string (settings, "name", "Foo");

  folder_info = phosh_folder_info_new_from_folder_path ("foo");

  return folder_info;
}


static void
test_phosh_app_grid_folder_button_new (void)
{
  g_autoptr (PhoshFolderInfo) info, got_info;
  g_autofree char *label;
  GtkWidget *button;

  info = create_dummy_folder_info ();
  button = phosh_app_grid_folder_button_new_from_folder_info (info);
  g_assert_true (PHOSH_IS_APP_GRID_FOLDER_BUTTON (button));

  g_object_get (button, "folder-info", &got_info, NULL);
  g_assert_true (info == got_info);

  g_object_get (button, "label", &label, NULL);
  g_assert_cmpstr (label, ==, "Foo");

  gtk_widget_destroy (button);
}


static void
test_phosh_app_grid_folder_button_finalize_apps (void)
{
  const char *const app_ids[] = { "demo.app.First.desktop", "demo.app.Second.desktop", NULL };
  g_autoptr (GSettings) settings = NULL;
  PhoshFolderInfo *folder_info;
  GAppInfo *first, *second;
  GListModel *apps;
  GtkWidget *button;

  settings = g_settings_new_with_path ("org.gnome.desktop.app-folders.folder",
                                       "/org/gnome/desktop/app-folders/folders/foo/");
  g_settings_set_strv (settings, "apps", app_ids);

  folder_info = phosh_folder_info_new_from_folder_path ("foo");
  apps = phosh_folder_info_get_app_infos (folder_info);
  g_assert_cmpint (g_list_model_get_n_items (apps), ==, 2);
  first = g_list_model_get_item (apps, 0);
  second = g_list_model_get_item (apps, 1);

  button = g_object_ref_sink (phosh_app_grid_folder_button_new_from_folder_info (folder_info));
  gtk_widget_destroy (button);
  g_assert_finalize_object (button);
  g_assert_finalize_object (folder_info);

  /* If we leak in the folder this won't be the last refs */
  g_assert_finalize_object (first);
  g_assert_finalize_object (second);

  g_settings_reset (settings, "apps");
}


int
main (int argc, char *argv[])
{
  gtk_test_init (&argc, &argv, NULL);

  g_test_add_func ("/phosh/app-grid-folder-button/new", test_phosh_app_grid_folder_button_new);
  g_test_add_func ("/phosh/app-grid-folder-button/finalize_apps",
                   test_phosh_app_grid_folder_button_finalize_apps);

  return g_test_run ();
}
