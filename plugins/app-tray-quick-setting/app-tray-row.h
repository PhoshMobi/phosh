/*
 * Copyright (C) 2026 The Phosh Developers
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <gdk-pixbuf/gdk-pixbuf.h>
#include <gtk/gtk.h>

G_BEGIN_DECLS

#define PHOSH_TYPE_APP_TRAY_ROW (phosh_app_tray_row_get_type ())
G_DECLARE_FINAL_TYPE (PhoshAppTrayRow, phosh_app_tray_row, PHOSH, APP_TRAY_ROW, GtkListBoxRow)

void     phosh_app_tray_row_set_title       (PhoshAppTrayRow *self, const char *title);
void     phosh_app_tray_row_set_subtitle    (PhoshAppTrayRow *self, const char *subtitle);
void     phosh_app_tray_row_set_icon_name   (PhoshAppTrayRow *self, const char *icon_name);
void     phosh_app_tray_row_set_icon_pixbuf (PhoshAppTrayRow *self, GdkPixbuf *pixbuf);

G_END_DECLS
