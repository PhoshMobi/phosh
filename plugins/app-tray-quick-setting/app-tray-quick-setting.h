/*
 * Copyright (C) 2026 The Phosh Developers
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include "quick-setting.h"

G_BEGIN_DECLS

#define PHOSH_TYPE_APP_TRAY_QUICK_SETTING (phosh_app_tray_quick_setting_get_type ())

G_DECLARE_FINAL_TYPE (PhoshAppTrayQuickSetting,
                      phosh_app_tray_quick_setting,
                      PHOSH, APP_TRAY_QUICK_SETTING, PhoshQuickSetting)

G_END_DECLS
