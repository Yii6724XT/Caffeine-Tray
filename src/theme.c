/*
 * theme.c — Linux desktop color-scheme detection and monitoring
 *
 * See theme.h for the priority order.
 */

#include "theme.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <errno.h>
#include <dbus/dbus.h>

/* Portal service/interface used by xdg-desktop-portal */
#define PORTAL_SERVICE  "org.freedesktop.portal.Desktop"
#define PORTAL_PATH     "/org/freedesktop/portal/desktop"
#define PORTAL_IFACE    "org.freedesktop.portal.Settings"
#define PORTAL_READ     "Read"

/* Short timeout for one-shot D-Bus queries (ms) so we don't block
 * startup if the portal or a DE service is not responding. */
#define QUERY_TIMEOUT_MS 1000

/* ──────────────────────────────────────────────
 * Environment override
 * ────────────────────────────────────────────── */
static ThemePreference theme_env_override(void) {
    const char *dark = getenv("CAFFEINE_FORCE_DARK");
    const char *light = getenv("CAFFEINE_FORCE_LIGHT");

    if (dark && (dark[0] == '1' || strcasecmp(dark, "true") == 0 ||
                 strcasecmp(dark, "yes") == 0))
        return THEME_DARK;

    if (light && (light[0] == '1' || strcasecmp(light, "true") == 0 ||
                  strcasecmp(light, "yes") == 0))
        return THEME_LIGHT;

    return THEME_UNKNOWN;
}

/* ──────────────────────────────────────────────
 * xdg-desktop-portal
 * ────────────────────────────────────────────── */
ThemePreference theme_from_portal_value(dbus_uint32_t value) {
    /* https://flatpak.github.io/xdg-desktop-portal/docs/
     *    doc-org.freedesktop.portal.Settings.html
     * 0 = no preference, 1 = prefer dark, 2 = prefer light */
    switch (value) {
        case 1: return THEME_DARK;
        case 2: return THEME_LIGHT;
        default: return THEME_UNKNOWN;
    }
}

static ThemePreference detect_via_portal(DBusConnection *conn) {
    DBusMessage *call, *reply;
    DBusError err = DBUS_ERROR_INIT;
    ThemePreference pref = THEME_UNKNOWN;

    call = dbus_message_new_method_call(
        PORTAL_SERVICE, PORTAL_PATH,
        PORTAL_IFACE, PORTAL_READ);
    if (!call) return THEME_UNKNOWN;

    const char *ns = "org.freedesktop.appearance";
    const char *key = "color-scheme";
    dbus_message_append_args(call,
                             DBUS_TYPE_STRING, &ns,
                             DBUS_TYPE_STRING, &key,
                             DBUS_TYPE_INVALID);

    reply = dbus_connection_send_with_reply_and_block(conn, call,
                                                      QUERY_TIMEOUT_MS, &err);
    dbus_message_unref(call);

    if (reply) {
        DBusMessageIter iter, variant;
        dbus_message_iter_init(reply, &iter);
        if (dbus_message_iter_get_arg_type(&iter) == DBUS_TYPE_VARIANT) {
            dbus_message_iter_recurse(&iter, &variant);
            if (dbus_message_iter_get_arg_type(&variant) == DBUS_TYPE_UINT32) {
                dbus_uint32_t val;
                dbus_message_iter_get_basic(&variant, &val);
                pref = theme_from_portal_value(val);
            }
        }
        dbus_message_unref(reply);
    } else {
        dbus_error_free(&err);
    }

    return pref;
}

/* ──────────────────────────────────────────────
 * GTK settings.ini fallback
 * ────────────────────────────────────────────── */
static ThemePreference detect_via_gtk(void) {
    const char *home = getenv("HOME");
    if (!home) return THEME_UNKNOWN;

    const char *rel_paths[] = {
        "/.config/gtk-4.0/settings.ini",
        "/.config/gtk-3.0/settings.ini",
        NULL
    };
    char path[1024];
    char buf[1024];
    int i;

    for (i = 0; rel_paths[i]; i++) {
        int n = snprintf(path, sizeof(path), "%s%s", home, rel_paths[i]);
        if (n < 0 || (size_t) n >= sizeof(path))
            continue;

        FILE *fp = fopen(path, "r");
        if (!fp) continue;

        while (fgets(buf, sizeof(buf), fp)) {
            /* Strip trailing newline */
            size_t len = strlen(buf);
            while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r'))
                buf[--len] = '\0';

            if (strcmp(buf, "gtk-application-prefer-dark-theme=true") == 0) {
                fclose(fp);
                return THEME_DARK;
            }
        }
        fclose(fp);
    }

    return THEME_UNKNOWN;
}

/* ──────────────────────────────────────────────
 * Public API
 * ────────────────────────────────────────────── */
ThemePreference theme_query(DBusConnection *conn) {
    ThemePreference pref;

    pref = theme_env_override();
    if (pref != THEME_UNKNOWN) {
        printf("[theme] Environment override: %s\n",
               pref == THEME_DARK ? "dark" : "light");
        return pref;
    }

    pref = detect_via_portal(conn);
    if (pref != THEME_UNKNOWN) {
        printf("[theme] Portal color-scheme: %s\n",
               pref == THEME_DARK ? "dark" : "light");
        return pref;
    }

    pref = detect_via_gtk();
    if (pref == THEME_DARK) {
        printf("[theme] GTK settings.ini: dark\n");
        return THEME_DARK;
    }

    printf("[theme] No theme preference found, defaulting to light\n");
    return THEME_LIGHT;
}

void theme_add_matches(DBusConnection *conn) {
    DBusError err = DBUS_ERROR_INIT;

    /* Frontend signal from xdg-desktop-portal */
    const char *rule = "type='signal',"
            "interface='" PORTAL_IFACE "',"
            "member='SettingChanged'";
    dbus_bus_add_match(conn, rule, &err);
    if (dbus_error_is_set(&err)) {
        fprintf(stderr, "[theme] Warning: add portal match failed: %s\n",
                err.message);
        dbus_error_free(&err);
    }

    /* Backend implementation signal (some compositors emit this directly) */
    dbus_error_init(&err);
    const char *impl_rule = "type='signal',"
            "interface='org.freedesktop.impl.portal.Settings',"
            "member='SettingChanged'";
    dbus_bus_add_match(conn, impl_rule, &err);
    if (dbus_error_is_set(&err)) {
        fprintf(stderr, "[theme] Warning: add impl-portal match failed: %s\n",
                err.message);
        dbus_error_free(&err);
    }
}

/* Parse a SettingChanged signal:
 *   (namespace, key, value) where value is variant
 * Return TRUE if the signal is about org.freedesktop.appearance/color-scheme. */
dbus_bool_t theme_parse_change_signal(DBusMessage *msg,
                                      ThemePreference *out_pref) {
    if (!dbus_message_is_signal(msg, PORTAL_IFACE, "SettingChanged") &&
        !dbus_message_is_signal(msg, "org.freedesktop.impl.portal.Settings",
                                "SettingChanged"))
        return FALSE;

    DBusMessageIter args, variant;
    const char *ns = NULL, *key = NULL;
    dbus_uint32_t val = 0;

    dbus_message_iter_init(msg, &args);
    if (dbus_message_iter_get_arg_type(&args) != DBUS_TYPE_STRING)
        return FALSE;
    dbus_message_iter_get_basic(&args, &ns);
    if (!dbus_message_iter_next(&args))
        return FALSE;
    if (dbus_message_iter_get_arg_type(&args) != DBUS_TYPE_STRING)
        return FALSE;
    dbus_message_iter_get_basic(&args, &key);
    if (!dbus_message_iter_next(&args))
        return FALSE;
    if (dbus_message_iter_get_arg_type(&args) != DBUS_TYPE_VARIANT)
        return FALSE;

    dbus_message_iter_recurse(&args, &variant);
    if (dbus_message_iter_get_arg_type(&variant) != DBUS_TYPE_UINT32)
        return FALSE;
    dbus_message_iter_get_basic(&variant, &val);

    if (strcmp(ns, "org.freedesktop.appearance") != 0 ||
        strcmp(key, "color-scheme") != 0)
        return FALSE;

    ThemePreference pref = theme_from_portal_value(val);
    if (pref == THEME_UNKNOWN)
        return FALSE;

    if (out_pref)
        *out_pref = pref;

    return TRUE;
}
