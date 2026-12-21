/*
 * Copyright (C) 2026 The Phosh Developers
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "phosh-plugin-prefs-config.h"
#include "app-tray-quick-setting-prefs.h"

#define APP_TRAY_QUICK_SETTING_SCHEMA_ID "mobi.phosh.plugins.app-tray-quick-setting"

struct _PhoshAppTrayQuickSettingPrefs {
  AdwPreferencesDialog parent;

  AdwSwitchRow        *tray_apps;
  AdwSwitchRow        *background_apps;
};

G_DEFINE_TYPE (PhoshAppTrayQuickSettingPrefs, phosh_app_tray_quick_setting_prefs,
               ADW_TYPE_PREFERENCES_DIALOG);


static void
phosh_app_tray_quick_setting_prefs_class_init (PhoshAppTrayQuickSettingPrefsClass *klass)
{
  GtkWidgetClass *widget_class = GTK_WIDGET_CLASS (klass);

  gtk_widget_class_set_template_from_resource (widget_class,
                                               "/mobi/phosh/plugins/"
                                               "app-tray-quick-setting-prefs/prefs.ui");
  gtk_widget_class_bind_template_child (widget_class, PhoshAppTrayQuickSettingPrefs, tray_apps);
  gtk_widget_class_bind_template_child (widget_class, PhoshAppTrayQuickSettingPrefs,
                                        background_apps);
}


static void
phosh_app_tray_quick_setting_prefs_init (PhoshAppTrayQuickSettingPrefs *self)
{
  g_autoptr (GSettings) settings = g_settings_new (APP_TRAY_QUICK_SETTING_SCHEMA_ID);

  gtk_widget_init_template (GTK_WIDGET (self));

  g_settings_bind (settings, "track-sni-apps", self->tray_apps, "active", G_SETTINGS_BIND_DEFAULT);
  g_settings_bind (settings, "track-background-apps", self->background_apps, "active",
                   G_SETTINGS_BIND_DEFAULT);
}
