/*
 * Copyright (C) 2026 The Phosh Developers
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <gio/gio.h>

G_BEGIN_DECLS

#define PHOSH_TYPE_DBUS_NAME_WATCHER (phosh_dbus_name_watcher_get_type ())

G_DECLARE_FINAL_TYPE (PhoshDBusNameWatcher, phosh_dbus_name_watcher, PHOSH, DBUS_NAME_WATCHER, GObject)

PhoshDBusNameWatcher *phosh_dbus_name_watcher_get_default (void);

G_END_DECLS
