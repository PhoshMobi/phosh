/*
 * Copyright (C) 2026 The Phosh Developers
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * AppTray - Phosh quick setting for tray applications.
 */

#include "app-tray-quick-setting.h"
#include "app-tray-row.h"
#include "app-tray-sni.h"

#include <gio/gio.h>
#include <glib/gi18n.h>
#include <gtk/gtk.h>
#include <string.h>

/**
 * PhoshAppTrayQuickSetting:
 *
 * A quick setting listing registered StatusNotifierItems.
 */

struct _PhoshAppTrayQuickSetting {
  PhoshQuickSetting parent;

  PhoshStatusIcon  *info;
  GtkListBox       *list_box;

  PhoshAppTraySni  *sni;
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


static GtkWidget *
create_row (gpointer data, gpointer user_data)
{
  PhoshAppTraySniItem *item = data;
  GtkWidget *row = g_object_new (PHOSH_TYPE_APP_TRAY_ROW, NULL);

  g_object_set_data_full (G_OBJECT (row), "item", g_object_ref (item), g_object_unref);
  g_signal_connect_object (item, "changed", G_CALLBACK (update_row), row, G_CONNECT_SWAPPED);
  update_row (PHOSH_APP_TRAY_ROW (row));
  gtk_widget_set_visible (row, TRUE);

  return row;
}


static void
update_count (PhoshAppTrayQuickSetting *self, GParamSpec *pspec)
{
  guint n;
  g_autofree char *count = NULL;

  if (!self->sni)
    return;

  n = g_list_model_get_n_items (phosh_app_tray_sni_get_items (self->sni));
  count = g_strdup_printf (ngettext ("%u app", "%u apps", n), n);
  phosh_status_icon_set_info (self->info, count);
}


static void
on_row_activated (PhoshAppTrayQuickSetting *self, GtkListBoxRow *row)
{
  GListModel *items = phosh_app_tray_sni_get_items (self->sni);
  g_autoptr (PhoshAppTraySniItem) item = NULL;
  int index = gtk_list_box_row_get_index (row);

  if (index < 0)
    return;

  item = g_list_model_get_item (items, index);
  if (item)
    phosh_app_tray_sni_item_activate (item);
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

  g_clear_object (&self->sni);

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
  GListModel *items;

  gtk_widget_init_template (GTK_WIDGET (self));
  setup_quick_setting_accessibility (self);

  /* Make the bundled status icon available to the icon theme. */
  gtk_icon_theme_add_resource_path (gtk_icon_theme_get_default (),
                                    "/mobi/phosh/plugins/app-tray-quick-setting/icons");

  self->sni = phosh_app_tray_sni_new ();
  items = phosh_app_tray_sni_get_items (self->sni);
  gtk_list_box_bind_model (self->list_box, items, create_row, NULL, NULL);
  g_signal_connect_object (items, "notify::n-items", G_CALLBACK (update_count), self,
                           G_CONNECT_SWAPPED);
  update_count (self, NULL);
}
