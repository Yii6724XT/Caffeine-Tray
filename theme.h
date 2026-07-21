/*
 * theme.h — Linux desktop color-scheme detection and monitoring
 *
 * Priority:
 *   1. Environment override (CAFFEINE_FORCE_DARK / CAFFEINE_FORCE_LIGHT)
 *   2. xdg-desktop-portal Settings (org.freedesktop.appearance color-scheme)
 *   3. GTK settings.ini (gtk-3.0 / gtk-4.0)
 *   4. Default to light
 */

#ifndef THEME_H
#define THEME_H

#include <dbus/dbus.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    THEME_LIGHT = 0,
    THEME_DARK  = 1,
    THEME_UNKNOWN = -1
} ThemePreference;

/* Convert a portal color-scheme value to a preference.
 *   0 = no preference, 1 = prefer dark, 2 = prefer light */
ThemePreference theme_from_portal_value(dbus_uint32_t value);

/* Query the current color-scheme preference.  Returns THEME_LIGHT
 * if nothing is available.  Uses short timeouts for all D-Bus calls. */
ThemePreference theme_query(DBusConnection *conn);

/* Add D-Bus match rules needed to receive theme-change signals.
 * Safe to call even if portal is unavailable. */
void theme_add_matches(DBusConnection *conn);

/* Return TRUE if msg is a theme-change signal we care about.
 * If out_pref is non-NULL, write the new preference there. */
dbus_bool_t theme_parse_change_signal(DBusMessage *msg,
                                      ThemePreference *out_pref);

#ifdef __cplusplus
}
#endif

#endif /* THEME_H */
