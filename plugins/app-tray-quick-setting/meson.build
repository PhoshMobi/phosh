name = 'app-tray-quick-setting'

sni_interface_files = files(
  'dbus/org.kde.StatusNotifierItem.xml',
  'dbus/org.kde.StatusNotifierWatcher.xml',
)

app_tray_quick_setting_generated_sources = gnome.gdbus_codegen(
  'sni',
  sources: sni_interface_files,
  interface_prefix: 'org.kde.',
  namespace: 'SniImpl',
)

app_tray_quick_setting_resources = gnome.compile_resources(
  'phosh-plugin-app-tray-quick-setting-resources',
  'app-tray-quick-setting.gresources.xml',
  c_name: 'phosh_plugin_app_tray_quick_setting',
)

app_tray_quick_setting_plugin_sources = files(
  'phosh-plugin-app-tray-quick-setting.c',
  'app-tray-background.c',
  'app-tray-quick-setting.c',
  'app-tray-row.c',
  'app-tray-sni.c',
)

phosh_app_tray_quick_setting_plugin = shared_module(
  'phosh-plugin-app-tray-quick-setting',
  app_tray_quick_setting_generated_sources,
  app_tray_quick_setting_plugin_sources,
  app_tray_quick_setting_resources,
  c_args: [
    '-DG_LOG_DOMAIN="phosh-plugin-@0@"'.format(name),
    '-DPLUGIN_NAME="@0@"'.format(name),
  ],
  dependencies: [gmobile_dep, plugin_dep],
  install: true,
  install_dir: plugins_dir,
)

pluginconf = configuration_data()
pluginconf.set('name', name)
pluginconf.set('plugin_prefs_dir', plugin_prefs_dir)
pluginconf.set('plugins_dir', plugins_dir)

i18n.merge_file(
  input: configure_file(
    input: name + '.desktop.in.in',
    output: name + '.desktop.in',
    configuration: pluginconf,
  ),
  output: name + '.plugin',
  po_dir: meson.project_source_root() / 'po',
  install: true,
  install_dir: plugins_dir,
  type: 'desktop',
)

install_data(
  'icons/background-app-symbolic.svg',
  install_dir: phosh_plugin_icon_dir,
)

app_tray_quick_setting_schema = 'mobi.phosh.plugins.app-tray-quick-setting.gschema.xml'
compiled = gnome.compile_schemas(depend_files: app_tray_quick_setting_schema)
compile_schemas = find_program('glib-compile-schemas', required: false)
if compile_schemas.found()
  test(
    'Validate @0@ schema file'.format(app_tray_quick_setting_schema),
    compile_schemas,
    args: ['--strict', '--dry-run', meson.current_source_dir()],
  )
endif
install_data(
  app_tray_quick_setting_schema,
  install_dir: 'share/glib-2.0/schemas',
)

subdir('prefs')
