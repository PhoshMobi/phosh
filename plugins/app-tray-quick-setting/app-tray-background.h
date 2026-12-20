/*
 * Copyright (C) 2026 The Phosh Developers
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * AppTray background - Apps running in the background
 */

#pragma once

#include <gio/gdesktopappinfo.h>
#include <gio/gio.h>

G_BEGIN_DECLS

#define PHOSH_TYPE_APP_TRAY_BACKGROUND (phosh_app_tray_background_get_type ())
G_DECLARE_FINAL_TYPE (PhoshAppTrayBackground, phosh_app_tray_background,
                      PHOSH, APP_TRAY_BACKGROUND, GObject)

#define PHOSH_TYPE_APP_TRAY_BACKGROUND_APP (phosh_app_tray_background_app_get_type ())
G_DECLARE_FINAL_TYPE (PhoshAppTrayBackgroundApp, phosh_app_tray_background_app,
                      PHOSH, APP_TRAY_BACKGROUND_APP, GObject)

PhoshAppTrayBackground *phosh_app_tray_background_new (void);
GListModel             *phosh_app_tray_background_get_apps (PhoshAppTrayBackground *self);

const char             *phosh_app_tray_background_app_get_app_id (PhoshAppTrayBackgroundApp *app);
const char             *phosh_app_tray_background_app_get_instance (PhoshAppTrayBackgroundApp *app);
/* Status set by the app via the Background portal, empty if there is none */
const char             *phosh_app_tray_background_app_get_message (PhoshAppTrayBackgroundApp *app);
GDesktopAppInfo        *phosh_app_tray_background_app_dup_app_info (PhoshAppTrayBackgroundApp *app);

G_END_DECLS
