/*
 * Copyright (C) 2026 The Phosh Developers
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * AppTray SNI - StatusNotifierItem watcher and host
 */

#pragma once

#include <gdk-pixbuf/gdk-pixbuf.h>
#include <gio/gio.h>

G_BEGIN_DECLS

#define PHOSH_TYPE_APP_TRAY_SNI (phosh_app_tray_sni_get_type ())
G_DECLARE_FINAL_TYPE (PhoshAppTraySni, phosh_app_tray_sni, PHOSH, APP_TRAY_SNI, GObject)

#define PHOSH_TYPE_APP_TRAY_SNI_ITEM (phosh_app_tray_sni_item_get_type ())
G_DECLARE_FINAL_TYPE (PhoshAppTraySniItem, phosh_app_tray_sni_item, PHOSH, APP_TRAY_SNI_ITEM, GObject)

PhoshAppTraySni      *phosh_app_tray_sni_new (void);
GListModel            *phosh_app_tray_sni_get_items (PhoshAppTraySni *self);
GDBusProxy            *phosh_app_tray_sni_item_get_proxy (PhoshAppTraySniItem *item);
void                   phosh_app_tray_sni_item_activate (PhoshAppTraySniItem *item);

const char            *phosh_app_tray_sni_item_get_id (PhoshAppTraySniItem *item);
const char            *phosh_app_tray_sni_item_get_title (PhoshAppTraySniItem *item);
const char            *phosh_app_tray_sni_item_get_icon_name (PhoshAppTraySniItem *item);
GdkPixbuf             *phosh_app_tray_sni_item_get_icon_pixbuf (PhoshAppTraySniItem *item);

/* Whether the item asked for attention (e.g. unread messages), in
 * which case the attention icon should be preferred. */
gboolean               phosh_app_tray_sni_item_needs_attention (PhoshAppTraySniItem *item);
const char            *phosh_app_tray_sni_item_get_attention_icon_name (PhoshAppTraySniItem *item);
GdkPixbuf             *phosh_app_tray_sni_item_get_attention_icon_pixbuf (PhoshAppTraySniItem *item);

/* Title from the ToolTip property ("(sa(iiay)ss)" -> field 2), often
 * the only human readable name for Electron based items whose Title
 * is a generated string like "chrome_xxx". */
char                  *phosh_app_tray_sni_item_get_tooltip_title (PhoshAppTraySniItem *item);

G_END_DECLS
