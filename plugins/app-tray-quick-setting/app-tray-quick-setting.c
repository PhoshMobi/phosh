/*
 * Copyright (C) 2026 The Phosh Developers
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * AppTray - Phosh quick setting for tray applications.
 */

#include "app-tray-quick-setting.h"
#include "app-tray-background.h"
#include "app-tray-row.h"
#include "app-tray-sni.h"
#include "shell.h"

#include <gio/gio.h>
#include <glib/gi18n.h>
#include <gtk/gtk.h>
#include <string.h>

#define APP_TRAY_QUICK_SETTING_SCHEMA_ID "mobi.phosh.plugins.app-tray-quick-setting"
#define KEY_TRACK_SNI_APPS               "track-sni-apps"
#define KEY_TRACK_BACKGROUND_APPS        "track-background-apps"

/**
 * PhoshAppTrayQuickSetting:
 *
 * A quick setting listing registered StatusNotifierItems and the apps running in the
 * background.
 */

struct _PhoshAppTrayQuickSetting {
  PhoshQuickSetting       parent;

  PhoshStatusIcon        *info;
  GtkListBox             *list_box;

  GSettings              *settings;
  PhoshAppTraySni        *sni;
  PhoshAppTrayBackground *background;
  GListStore             *apps; /* The tray items followed by the background apps */
};

G_DEFINE_TYPE (PhoshAppTrayQuickSetting, phosh_app_tray_quick_setting, PHOSH_TYPE_QUICK_SETTING)


static void
set_accessible_name (GtkWidget *widget, const char *name)
{
  AtkObject *accessible;

  accessible = gtk_widget_get_accessible (widget);
  if (accessible != NULL)
    atk_object_set_name (accessible, name);
}


static void
setup_quick_setting_accessibility (PhoshAppTrayQuickSetting *self)
{
  g_autoptr (GList) children = gtk_container_get_children (GTK_CONTAINER (self));

  /* Give the primary and menu buttons stable accessible names. */
  for (GList *l = children; l != NULL; l = l->next) {
    GtkWidget *child = l->data;
    GtkWidget *button_child;

    if (!GTK_IS_BUTTON (child))
      continue;

    button_child = gtk_bin_get_child (GTK_BIN (child));
    if (GTK_IS_IMAGE (button_child))
      set_accessible_name (child, _("Open tray application list"));
    else
      set_accessible_name (child, _("Show tray applications"));
  }
}


/* Do not open client-supplied paths on the shell's main thread. */
static gboolean
icon_name_is_usable (GtkIconTheme *theme, const char *name)
{
  return name && *name && !strchr (name, '/') && gtk_icon_theme_has_icon (theme, name);
}


static void
get_item_icon (PhoshAppTraySniItem *item, GdkPixbuf **pixbuf, const char **icon_name)
{
  GtkIconTheme *theme = gtk_icon_theme_get_default ();
  const char *name;

  *pixbuf = NULL;
  *icon_name = NULL;

  if (phosh_app_tray_sni_item_needs_attention (item)) {
    *pixbuf = phosh_app_tray_sni_item_get_attention_icon_pixbuf (item);
    if (*pixbuf)
      return;

    name = phosh_app_tray_sni_item_get_attention_icon_name (item);
    if (icon_name_is_usable (theme, name)) {
      *icon_name = name;
      return;
    }
  }

  *pixbuf = phosh_app_tray_sni_item_get_icon_pixbuf (item);
  if (*pixbuf)
    return;

  name = phosh_app_tray_sni_item_get_icon_name (item);
  if (!icon_name_is_usable (theme, name))
    name = phosh_app_tray_sni_item_get_id (item);
  if (icon_name_is_usable (theme, name)) {
    *icon_name = name;
    return;
  }

  *icon_name = "application-x-executable-symbolic";
}


static void
update_row (PhoshAppTrayRow *row)
{
  PhoshAppTraySniItem *item = g_object_get_data (G_OBJECT (row), "item");
  g_autofree char *tooltip_title = NULL;
  g_autoptr (GdkPixbuf) pixbuf = NULL;
  const char *icon_name = NULL;
  const char *text;

  get_item_icon (item, &pixbuf, &icon_name);

  /* Prefer the SNI title over generated ones. */
  text = phosh_app_tray_sni_item_get_title (item);
  if (text == NULL || *text == '\0') {
    tooltip_title = phosh_app_tray_sni_item_get_tooltip_title (item);
    text = tooltip_title;
  }
  if (text == NULL || *text == '\0')
    text = phosh_app_tray_sni_item_get_id (item);
  if (text == NULL || *text == '\0')
    text = _("Unknown application");

  g_object_set (row,
                "icon-pixbuf", pixbuf,
                "icon-name", pixbuf ? NULL : icon_name,
                "title", text,
                NULL);
}


static void
update_background_row (PhoshAppTrayRow *row)
{
  PhoshAppTrayBackgroundApp *app = g_object_get_data (G_OBJECT (row), "item");
  g_autoptr (GDesktopAppInfo) info = phosh_app_tray_background_app_dup_app_info (app);
  GtkIconTheme *theme = gtk_icon_theme_get_default ();
  const char *app_id = phosh_app_tray_background_app_get_app_id (app);
  const char *icon_name = NULL;
  const char *title = app_id;

  if (info != NULL) {
    GIcon *icon = g_app_info_get_icon (G_APP_INFO (info));

    title = g_app_info_get_display_name (G_APP_INFO (info));
    if (G_IS_THEMED_ICON (icon)) {
      const char * const *names = g_themed_icon_get_names (G_THEMED_ICON (icon));

      /* Find us an icon name */
      for (int i = 0; names && names[i] && !icon_name; i++) {
        if (icon_name_is_usable (theme, names[i]))
          icon_name = names[i];
      }
    }
  }
  if (icon_name == NULL && icon_name_is_usable (theme, app_id))
    icon_name = app_id;
  if (icon_name == NULL)
    icon_name = "application-x-executable-symbolic";

  g_object_set (row,
                "icon-name", icon_name,
                "title", title,
                "subtitle", phosh_app_tray_background_app_get_message (app),
                NULL);
}


static GtkWidget *
create_row (gpointer data, gpointer user_data)
{
  GtkWidget *row = g_object_new (PHOSH_TYPE_APP_TRAY_ROW, NULL);

  g_object_set_data_full (G_OBJECT (row), "item", g_object_ref (data), g_object_unref);
  if (PHOSH_IS_APP_TRAY_SNI_ITEM (data)) {
    g_signal_connect_object (data, "changed", G_CALLBACK (update_row), row, G_CONNECT_SWAPPED);
    update_row (PHOSH_APP_TRAY_ROW (row));
  } else {
    update_background_row (PHOSH_APP_TRAY_ROW (row));
  }
  gtk_widget_set_visible (row, TRUE);

  return row;
}

/* Mirror a change of one of the item models into the combined one at @offset */
static void
splice_apps (PhoshAppTrayQuickSetting *self,
             GListModel               *items,
             guint                     offset,
             guint                     position,
             guint                     removed,
             guint                     added)
{
  g_autoptr (GPtrArray) additions = g_ptr_array_new_full (added, g_object_unref);

  for (guint i = 0; i < added; i++)
    g_ptr_array_add (additions, g_list_model_get_item (items, position + i));

  g_list_store_splice (self->apps, offset + position, removed, additions->pdata, added);
}


/* The background apps follow the tray items in the combined model */
static guint
get_background_offset (PhoshAppTrayQuickSetting *self)
{
  if (self->sni == NULL)
    return 0;

  return g_list_model_get_n_items (phosh_app_tray_sni_get_items (self->sni));
}


static void
on_sni_items_changed (PhoshAppTrayQuickSetting *self,
                      guint                     position,
                      guint                     removed,
                      guint                     added,
                      GListModel               *items)
{
  splice_apps (self, items, 0, position, removed, added);
}


static void
on_background_items_changed (PhoshAppTrayQuickSetting *self,
                             guint                     position,
                             guint                     removed,
                             guint                     added,
                             GListModel               *items)
{
  splice_apps (self, items, get_background_offset (self), position, removed, added);
}


static void
set_track_sni (PhoshAppTrayQuickSetting *self, gboolean track)
{
  GListModel *items;

  if (track == (self->sni != NULL))
    return;

  if (track) {
    self->sni = phosh_app_tray_sni_new ();
    items = phosh_app_tray_sni_get_items (self->sni);
    g_signal_connect_object (items, "items-changed",
                             G_CALLBACK (on_sni_items_changed),
                             self,
                             G_CONNECT_SWAPPED);
    on_sni_items_changed (self, 0, 0, g_list_model_get_n_items (items), items);
    return;
  }

  /* Dropping the object releases the watcher and host names */
  items = phosh_app_tray_sni_get_items (self->sni);
  g_signal_handlers_disconnect_by_data (items, self);
  g_list_store_splice (self->apps, 0, g_list_model_get_n_items (items), NULL, 0);
  g_clear_object (&self->sni);
}


static void
set_track_background (PhoshAppTrayQuickSetting *self, gboolean track)
{
  GListModel *items;

  if (track == (self->background != NULL))
    return;

  if (track) {
    self->background = phosh_app_tray_background_new ();
    items = phosh_app_tray_background_get_apps (self->background);
    g_signal_connect_object (items, "items-changed",
                             G_CALLBACK (on_background_items_changed),
                             self,
                             G_CONNECT_SWAPPED);
    on_background_items_changed (self, 0, 0, g_list_model_get_n_items (items), items);
    return;
  }

  items = phosh_app_tray_background_get_apps (self->background);
  g_signal_handlers_disconnect_by_data (items, self);
  g_list_store_splice (self->apps,
                       get_background_offset (self),
                       g_list_model_get_n_items (items),
                       NULL,
                       0);
  g_clear_object (&self->background);
}


static void
on_track_sni_changed (PhoshAppTrayQuickSetting *self)
{
  set_track_sni (self, g_settings_get_boolean (self->settings, KEY_TRACK_SNI_APPS));
}


static void
on_track_background_changed (PhoshAppTrayQuickSetting *self)
{
  set_track_background (self, g_settings_get_boolean (self->settings, KEY_TRACK_BACKGROUND_APPS));
}


static void
update_count (PhoshAppTrayQuickSetting *self, GParamSpec *pspec)
{
  guint n;
  g_autofree char *count = NULL;

  if (!self->apps)
    return;

  n = g_list_model_get_n_items (G_LIST_MODEL (self->apps));
  if (n == 0) {
    /* translators: Currently no running background applications */
    count = g_strdup (_("No Apps"));
  } else {
    /* translators: The number of running background applications */
    count = g_strdup_printf (ngettext ("%u App", "%u Apps", n), n);
  }
  phosh_status_icon_set_info (self->info, count);
}


/* For an app that is already running this brings up its window */
static void
activate_background_app (PhoshAppTrayQuickSetting *self, PhoshAppTrayBackgroundApp *app)
{
  g_autoptr (GDesktopAppInfo) info = phosh_app_tray_background_app_dup_app_info (app);
  g_autoptr (GdkAppLaunchContext) context = NULL;
  g_autoptr (GError) err = NULL;
  const char *app_id = phosh_app_tray_background_app_get_app_id (app);

  if (info == NULL) {
    g_warning ("No desktop file for %s", app_id);
    return;
  }

  context = gdk_display_get_app_launch_context (gtk_widget_get_display (GTK_WIDGET (self)));
  if (!g_app_info_launch (G_APP_INFO (info), NULL, G_APP_LAUNCH_CONTEXT (context), &err)) {
    g_warning ("Failed to launch %s: %s", app_id, err->message);
    return;
  }
  phosh_shell_fold_top_panel (phosh_shell_get_default ());
}


static void
on_row_activated (PhoshAppTrayQuickSetting *self, GtkListBoxRow *row)
{
  g_autoptr (GObject) item = NULL;
  int index = gtk_list_box_row_get_index (row);

  if (index < 0)
    return;

  item = g_list_model_get_item (G_LIST_MODEL (self->apps), index);
  if (PHOSH_IS_APP_TRAY_SNI_ITEM (item))
    phosh_app_tray_sni_item_activate (PHOSH_APP_TRAY_SNI_ITEM (item));
  else if (PHOSH_IS_APP_TRAY_BACKGROUND_APP (item))
    activate_background_app (self, PHOSH_APP_TRAY_BACKGROUND_APP (item));
}


static void
on_clicked (PhoshQuickSetting *setting)
{
  if (!phosh_quick_setting_get_can_show_status (setting))
    return;

  if (phosh_quick_setting_get_showing_status (setting))
    g_signal_emit_by_name (setting, "hide-status");
  else
    g_signal_emit_by_name (setting, "show-status");
}


static void
phosh_app_tray_quick_setting_dispose (GObject *object)
{
  PhoshAppTrayQuickSetting *self = PHOSH_APP_TRAY_QUICK_SETTING (object);

  g_clear_object (&self->settings);
  g_clear_object (&self->background);
  g_clear_object (&self->sni);
  g_clear_object (&self->apps);

  G_OBJECT_CLASS (phosh_app_tray_quick_setting_parent_class)->dispose (object);
}


static void
phosh_app_tray_quick_setting_class_init (PhoshAppTrayQuickSettingClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GtkWidgetClass *widget_class = GTK_WIDGET_CLASS (klass);

  object_class->dispose = phosh_app_tray_quick_setting_dispose;

  gtk_widget_class_set_template_from_resource (widget_class,
                                               "/mobi/phosh/plugins/app-tray-quick-setting/qs.ui");

  gtk_widget_class_bind_template_child (widget_class, PhoshAppTrayQuickSetting, info);
  gtk_widget_class_bind_template_child (widget_class, PhoshAppTrayQuickSetting, list_box);

  gtk_widget_class_bind_template_callback (widget_class, on_clicked);
  gtk_widget_class_bind_template_callback (widget_class, on_row_activated);
}


static void
phosh_app_tray_quick_setting_init (PhoshAppTrayQuickSetting *self)
{
  gtk_widget_init_template (GTK_WIDGET (self));
  setup_quick_setting_accessibility (self);

  /* Make the bundled status icon available to the icon theme. */
  gtk_icon_theme_add_resource_path (gtk_icon_theme_get_default (),
                                    "/mobi/phosh/plugins/app-tray-quick-setting/icons");

  self->apps = g_list_store_new (G_TYPE_OBJECT);
  gtk_list_box_bind_model (self->list_box, G_LIST_MODEL (self->apps), create_row, NULL, NULL);
  g_signal_connect_object (self->apps,
                           "notify::n-items",
                           G_CALLBACK (update_count),
                           self,
                           G_CONNECT_SWAPPED);

  self->settings = g_settings_new (APP_TRAY_QUICK_SETTING_SCHEMA_ID);
  g_signal_connect_object (self->settings,
                           "changed::" KEY_TRACK_SNI_APPS,
                           G_CALLBACK (on_track_sni_changed),
                           self,
                           G_CONNECT_SWAPPED);
  g_signal_connect_object (self->settings,
                           "changed::" KEY_TRACK_BACKGROUND_APPS,
                           G_CALLBACK (on_track_background_changed),
                           self,
                           G_CONNECT_SWAPPED);
  on_track_sni_changed (self);
  on_track_background_changed (self);
  update_count (self, NULL);

  g_object_bind_property (phosh_shell_get_default (), "locked",
                          self, "sensitive",
                          G_BINDING_INVERT_BOOLEAN);
}
