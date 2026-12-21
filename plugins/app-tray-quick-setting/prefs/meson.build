app_tray_quick_setting_prefs_resources = gnome.compile_resources(
  'phosh-plugin-prefs-app-tray-quick-setting-resources',
  'phosh-plugin-prefs-app-tray-quick-setting.gresources.xml',
  c_name: 'phosh_plugin_prefs_app_tray_quick_setting',
)

app_tray_quick_setting_plugin_prefs_sources = files(
  'app-tray-quick-setting-prefs.c',
  'app-tray-quick-setting-prefs.h',
  'phosh-plugin-prefs-app-tray-quick-setting.c',
)

phosh_app_tray_quick_setting_plugin_prefs = shared_module(
  'phosh-plugin-prefs-app-tray-quick-setting',
  app_tray_quick_setting_plugin_prefs_sources,
  app_tray_quick_setting_prefs_resources,
  c_args: [
    '-DG_LOG_DOMAIN="phosh-plugin-prefs-app-tray-quick-setting"',
    '-DPLUGIN_PREFS_NAME="@0@-prefs"'.format(name),
    '-DADW_VERSION_MIN_REQUIRED=@0@'.format(adw_ver_str),
  ],
  dependencies: plugin_prefs_dep,
  install: true,
  install_dir: plugin_prefs_dir,
)
