/*
 * common.h — Shared constants and global state for the caffeine tray
 */

#ifndef COMMON_H
#define COMMON_H

#include <signal.h>
#include <dbus/dbus.h>
#include "theme.h"

/* ──────────────────────────────────────────────
 * Application
 * ────────────────────────────────────────────── */
#define APP_NAME        "Caffeine"
#define APP_ID          "caffeine-tray"

/* ──────────────────────────────────────────────
 * StatusNotifierItem
 * ────────────────────────────────────────────── */
#define SNI_IFACE       "org.kde.StatusNotifierItem"
#define SNI_PATH        "/StatusNotifierItem"
#define WATCHER_SERVICE "org.kde.StatusNotifierWatcher"
#define WATCHER_PATH    "/StatusNotifierWatcher"
#define WATCHER_IFACE   "org.kde.StatusNotifierWatcher"

/* ──────────────────────────────────────────────
 * Screensaver inhibition
 * ────────────────────────────────────────────── */
#define SS_SERVICE  "org.freedesktop.ScreenSaver"
#define SS_PATH     "/org/freedesktop/ScreenSaver"
#define SS_IFACE    "org.freedesktop.ScreenSaver"

/* ──────────────────────────────────────────────
 * Custom app signal
 * ────────────────────────────────────────────── */
#define APP_IFACE       "com.caffeine.Tray"
#define APP_SIGNAL      "CaffeineToggled"

/* ──────────────────────────────────────────────
 * Icon dimensions
 * ────────────────────────────────────────────── */
#define ICON_W 22
#define ICON_H 22

/* ──────────────────────────────────────────────
 * Global state (defined in caffeine.c)
 * ────────────────────────────────────────────── */
extern DBusConnection     *g_conn;
extern volatile sig_atomic_t g_running;
extern int                 g_caffeine_on;
extern int                 g_dark_theme;
extern int                 g_click_count;

#endif /* COMMON_H */
