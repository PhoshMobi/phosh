/*
 * Copyright (C) 2026 The Phosh Developers
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Author: Cynosure <chenyuanverygood@gmail.com>
 */

#include "app-tray-row.h"

#define ICON_SIZE 32

enum {
  PROP_0,
  PROP_ICON_NAME,
  PROP_ICON_PIXBUF,
  PROP_TITLE,
  PROP_SUBTITLE,
  PROP_LAST_PROP
};
static GParamSpec *props[PROP_LAST_PROP];

struct _PhoshAppTrayRow {
  GtkListBoxRow parent;

  GtkImage     *icon;
  GtkLabel     *title_label;
  GtkLabel     *subtitle_label;

  char         *icon_name;
  GdkPixbuf    *icon_pixbuf;
  char         *title;
  char         *subtitle;
};

G_DEFINE_TYPE (PhoshAppTrayRow, phosh_app_tray_row, GTK_TYPE_LIST_BOX_ROW)


static void
update_icon (PhoshAppTrayRow *self)
{
  if (self->icon_pixbuf) {
    int w = gdk_pixbuf_get_width (self->icon_pixbuf);
    int h = gdk_pixbuf_get_height (self->icon_pixbuf);
    int sw = w >= h ? ICON_SIZE : MAX (1, w * ICON_SIZE / h);
    int sh = h >= w ? ICON_SIZE : MAX (1, h * ICON_SIZE / w);
    g_autoptr (GdkPixbuf) scaled = NULL;

    scaled = gdk_pixbuf_scale_simple (self->icon_pixbuf, sw, sh, GDK_INTERP_BILINEAR);
    gtk_image_set_from_pixbuf (self->icon, scaled);
  } else if (self->icon_name) {
    gtk_image_set_from_icon_name (self->icon, self->icon_name, GTK_ICON_SIZE_DND);
    gtk_image_set_pixel_size (self->icon, ICON_SIZE);
  } else {
    gtk_image_clear (self->icon);
  }
}


static void
set_accessible_name (PhoshAppTrayRow *self, const char *name)
{
  AtkObject *accessible;

  accessible = gtk_widget_get_accessible (GTK_WIDGET (self));
  if (accessible != NULL)
    atk_object_set_name (accessible, name);
}


static void
phosh_app_tray_row_set_property (GObject      *object,
                                 guint         property_id,
                                 const GValue *value,
                                 GParamSpec   *pspec)
{
  PhoshAppTrayRow *self = PHOSH_APP_TRAY_ROW (object);

  switch (property_id) {
  case PROP_ICON_NAME:
    phosh_app_tray_row_set_icon_name (self, g_value_get_string (value));
    break;
  case PROP_ICON_PIXBUF:
    phosh_app_tray_row_set_icon_pixbuf (self, g_value_get_object (value));
    break;
  case PROP_TITLE:
    phosh_app_tray_row_set_title (self, g_value_get_string (value));
    break;
  case PROP_SUBTITLE:
    phosh_app_tray_row_set_subtitle (self, g_value_get_string (value));
    break;
  default:
    G_OBJECT_WARN_INVALID_PROPERTY_ID (object, property_id, pspec);
  }
}


static void
phosh_app_tray_row_get_property (GObject    *object,
                                 guint       property_id,
                                 GValue     *value,
                                 GParamSpec *pspec)
{
  PhoshAppTrayRow *self = PHOSH_APP_TRAY_ROW (object);

  switch (property_id) {
  case PROP_ICON_NAME:
    g_value_set_string (value, self->icon_name);
    break;
  case PROP_ICON_PIXBUF:
    g_value_set_object (value, self->icon_pixbuf);
    break;
  case PROP_TITLE:
    g_value_set_string (value, self->title);
    break;
  case PROP_SUBTITLE:
    g_value_set_string (value, self->subtitle);
    break;
  default:
    G_OBJECT_WARN_INVALID_PROPERTY_ID (object, property_id, pspec);
  }
}


static void
phosh_app_tray_row_finalize (GObject *object)
{
  PhoshAppTrayRow *self = PHOSH_APP_TRAY_ROW (object);

  g_clear_pointer (&self->icon_name, g_free);
  g_clear_object (&self->icon_pixbuf);
  g_clear_pointer (&self->title, g_free);
  g_clear_pointer (&self->subtitle, g_free);

  G_OBJECT_CLASS (phosh_app_tray_row_parent_class)->finalize (object);
}


static void
phosh_app_tray_row_class_init (PhoshAppTrayRowClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GtkWidgetClass *widget_class = GTK_WIDGET_CLASS (klass);

  object_class->set_property = phosh_app_tray_row_set_property;
  object_class->get_property = phosh_app_tray_row_get_property;
  object_class->finalize = phosh_app_tray_row_finalize;

  /**
   * PhoshAppTrayRow:icon-name:
   *
   * The themed icon name shown before the title.
   */
  props[PROP_ICON_NAME] =
    g_param_spec_string ("icon-name", "", "",
                         NULL,
                         G_PARAM_READWRITE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);

  /**
   * PhoshAppTrayRow:icon-pixbuf:
   *
   * The pixbuf shown before the title, takes precedence over #PhoshAppTrayRow:icon-name.
   */
  props[PROP_ICON_PIXBUF] =
    g_param_spec_object ("icon-pixbuf", "", "",
                         GDK_TYPE_PIXBUF,
                         G_PARAM_READWRITE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);

  /**
   * PhoshAppTrayRow:title:
   *
   * The title shown in the row.
   */
  props[PROP_TITLE] =
    g_param_spec_string ("title", "", "",
                         NULL,
                         G_PARAM_READWRITE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);

  /**
   * PhoshAppTrayRow:subtitle:
   *
   * The text shown below the title, hidden when empty.
   */
  props[PROP_SUBTITLE] =
    g_param_spec_string ("subtitle", "", "",
                         NULL,
                         G_PARAM_READWRITE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);

  g_object_class_install_properties (object_class, PROP_LAST_PROP, props);

  gtk_widget_class_set_template_from_resource (widget_class,
                                               "/mobi/phosh/plugins/app-tray-quick-setting/app-tray-row.ui");
  gtk_widget_class_bind_template_child (widget_class, PhoshAppTrayRow, icon);
  gtk_widget_class_bind_template_child (widget_class, PhoshAppTrayRow, title_label);
  gtk_widget_class_bind_template_child (widget_class, PhoshAppTrayRow, subtitle_label);
}


static void
phosh_app_tray_row_init (PhoshAppTrayRow *self)
{
  gtk_widget_init_template (GTK_WIDGET (self));
}


void
phosh_app_tray_row_set_title (PhoshAppTrayRow *self, const char *title)
{
  g_return_if_fail (PHOSH_IS_APP_TRAY_ROW (self));

  if (g_strcmp0 (self->title, title) == 0)
    return;

  g_free (self->title);
  self->title = g_strdup (title);
  gtk_label_set_text (self->title_label, self->title ? self->title : "");
  set_accessible_name (self, self->title ? self->title : "");

  g_object_notify_by_pspec (G_OBJECT (self), props[PROP_TITLE]);
}


void
phosh_app_tray_row_set_subtitle (PhoshAppTrayRow *self, const char *subtitle)
{
  AtkObject *accessible;

  g_return_if_fail (PHOSH_IS_APP_TRAY_ROW (self));

  if (g_strcmp0 (self->subtitle, subtitle) == 0)
    return;

  g_free (self->subtitle);
  self->subtitle = g_strdup (subtitle);
  gtk_label_set_text (self->subtitle_label, self->subtitle ? self->subtitle : "");
  gtk_widget_set_visible (GTK_WIDGET (self->subtitle_label),
                          self->subtitle != NULL && *self->subtitle != '\0');

  accessible = gtk_widget_get_accessible (GTK_WIDGET (self));
  if (accessible != NULL)
    atk_object_set_description (accessible, self->subtitle ? self->subtitle : "");

  g_object_notify_by_pspec (G_OBJECT (self), props[PROP_SUBTITLE]);
}


void
phosh_app_tray_row_set_icon_name (PhoshAppTrayRow *self, const char *icon_name)
{
  g_return_if_fail (PHOSH_IS_APP_TRAY_ROW (self));

  if (g_strcmp0 (self->icon_name, icon_name) == 0)
    return;

  g_free (self->icon_name);
  self->icon_name = g_strdup (icon_name);
  update_icon (self);

  g_object_notify_by_pspec (G_OBJECT (self), props[PROP_ICON_NAME]);
}


void
phosh_app_tray_row_set_icon_pixbuf (PhoshAppTrayRow *self, GdkPixbuf *pixbuf)
{
  g_return_if_fail (PHOSH_IS_APP_TRAY_ROW (self));

  if (self->icon_pixbuf == pixbuf)
    return;

  g_set_object (&self->icon_pixbuf, pixbuf);
  update_icon (self);

  g_object_notify_by_pspec (G_OBJECT (self), props[PROP_ICON_PIXBUF]);
}
