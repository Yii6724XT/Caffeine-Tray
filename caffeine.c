/*
 * caffeine.c — Caffeine tray: inhibit screensaver via StatusNotifierItem
 *
 * Statically links libdbus-1, embeds 22x22 icons, registers on D-Bus
 * as a StatusNotifierItem. Left-click toggles screensaver inhibition
 * (Caffeine mode).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <time.h>
#include <dbus/dbus.h>

/* ──────────────────────────────────────────────
 * Configuration
 * ────────────────────────────────────────────── */
#define APP_NAME        "Caffeine"
#define APP_ID          "caffeine-tray"

#define SNI_IFACE       "org.kde.StatusNotifierItem"
#define SNI_PATH        "/StatusNotifierItem"
#define WATCHER_SERVICE "org.kde.StatusNotifierWatcher"
#define WATCHER_PATH    "/StatusNotifierWatcher"
#define WATCHER_IFACE   "org.kde.StatusNotifierWatcher"

/* Screensaver inhibition (Caffeine) */
#define SS_SERVICE  "org.freedesktop.ScreenSaver"
#define SS_PATH     "/org/freedesktop/ScreenSaver"
#define SS_IFACE    "org.freedesktop.ScreenSaver"

/* xdg-desktop-portal theme detection & file fallback */
#define PORTAL_SERVICE  "org.freedesktop.portal.Desktop"
#define PORTAL_PATH     "/org/freedesktop/portal/desktop"
#define PORTAL_IFACE    "org.freedesktop.portal.Settings"
#define PORTAL_READ     "Read"

/* Custom signal we emit on click */
#define APP_IFACE       "com.caffeine.Tray"
#define APP_SIGNAL      "CaffeineToggled"

/* ──────────────────────────────────────────────
 * Embedded 22x22 icon in ARGB big-endian format
 *
 * A simple green circle with a darker outline.
 * Generated offline: each pixel is 4 bytes A,R,G,B (big-endian).
 * ────────────────────────────────────────────── */
#define ICON_W 22
#define ICON_H 22

/* Icons: [caffeine_off/on][light/dark] */
static const unsigned char s_icon_data[2][2][ICON_W * ICON_H * 4] = {
    {  /* caffeine OFF */
        {  /* light theme */
#include "icon-cup-light.inc"
        },
        {  /* dark theme */
#include "icon-cup-dark.inc"
        },
    },
    {  /* caffeine ON */
        {  /* light theme */
#include "icon-coffee-light.inc"
        },
        {  /* dark theme */
#include "icon-coffee-dark.inc"
        },
    },
};
static int s_caffeine_on = 0;
static int s_dark_theme  = 0;

/* ──────────────────────────────────────────────
 * Global state
 * ────────────────────────────────────────────── */
static DBusConnection *s_conn = NULL;
static volatile sig_atomic_t s_running = 1;
static int s_click_count = 0;
static struct timespec s_last_right_click = {0, 0};

/* Caffeine (screensaver inhibition) state */
static dbus_uint32_t s_ss_cookie = 0;

/* Forward declarations */
static void emit_new_icon_signal(void);
static void emit_new_tooltip_signal(void);

/* ──────────────────────────────────────────────
 * Query and monitor color-scheme via D-Bus
 * ────────────────────────────────────────────── */
static int detect_dark_via_portal(void)
{
    DBusMessage *call, *reply;
    DBusError err = DBUS_ERROR_INIT;
    int dark = 0;

    call = dbus_message_new_method_call(
        PORTAL_SERVICE, PORTAL_PATH,
        PORTAL_IFACE, PORTAL_READ);
    if (!call) return -1;

    const char *ns   = "org.freedesktop.appearance";
    const char *key  = "color-scheme";
    dbus_message_append_args(call,
        DBUS_TYPE_STRING, &ns,
        DBUS_TYPE_STRING, &key,
        DBUS_TYPE_INVALID);

    reply = dbus_connection_send_with_reply_and_block(s_conn, call,
                DBUS_TIMEOUT_USE_DEFAULT, &err);
    dbus_message_unref(call);

    if (reply) {
        /* Read returns (variant) */
        DBusMessageIter iter, variant;
        dbus_message_iter_init(reply, &iter);
        if (dbus_message_iter_get_arg_type(&iter) == DBUS_TYPE_VARIANT) {
            dbus_message_iter_recurse(&iter, &variant);
            if (dbus_message_iter_get_arg_type(&variant) == DBUS_TYPE_UINT32) {
                dbus_uint32_t val;
                dbus_message_iter_get_basic(&variant, &val);
                dark = (val == 2);  /* 0=unspecified, 1=light, 2=dark */
            }
        }
        dbus_message_unref(reply);
    } else {
        dbus_error_free(&err);
    }

    return dark;
}

/* ──────────────────────────────────────────────
 * Fallback: parse GTK settings for dark theme
 * ────────────────────────────────────────────── */
static int detect_dark_via_gtk(void)
{
    const char *paths[] = {
        getenv("HOME"),
        NULL
    };
    const char *rel[] = {
        "/.config/gtk-4.0/settings.ini",
        "/.config/gtk-3.0/settings.ini",
        NULL
    };
    char buf[1024];
    int i, j;

    for (i = 0; rel[i]; i++) {
        const char *home = getenv("HOME");
        if (!home) continue;
        snprintf(buf, sizeof(buf), "%s%s", home, rel[i]);

        FILE *fp = fopen(buf, "r");
        if (!fp) continue;

        while (fgets(buf, sizeof(buf), fp)) {
            /* Strip trailing newline */
            size_t len = strlen(buf);
            while (len > 0 && (buf[len-1] == '\n' || buf[len-1] == '\r'))
                buf[--len] = '\0';

            if (strcmp(buf, "gtk-application-prefer-dark-theme=true") == 0) {
                fclose(fp);
                return 1;
            }
        }
        fclose(fp);
    }

    return 0;
}

/* ──────────────────────────────────────────────
 * Combined dark-theme detection
 *
 * Priority: GTK file > portal (portal often reports "light"
 * even on KDE dark mode; GTK config is more reliable).
 * ────────────────────────────────────────────── */
static int query_color_scheme(void)
{
    int gtk_dark = detect_dark_via_gtk();
    printf("[caffeine] GTK dark-theme: %s\n", gtk_dark ? "yes" : "no");
    if (gtk_dark) return 1;

    int portal = detect_dark_via_portal();
    if (portal > 0) {
        printf("[caffeine] Portal color-scheme: dark\n");
        return 1;
    }
    printf("[caffeine] Portal color-scheme: light or unavailable\n");
    return 0;
}

/* ──────────────────────────────────────────────
 * Update icon and tooltip to match current state+theme
 * ────────────────────────────────────────────── */
static void refresh_icon(void)
{
    emit_new_icon_signal();
    emit_new_tooltip_signal();
}

/* ──────────────────────────────────────────────
 * Caffeine: inhibit / uninhibit screensaver
 * ────────────────────────────────────────────── */
static void caffeine_enable(void)
{
    DBusMessage *call, *reply;
    DBusError err = DBUS_ERROR_INIT;
    const char *app_name = APP_NAME;
    const char *reason   = "Caffeine mode";

    call = dbus_message_new_method_call(SS_SERVICE, SS_PATH, SS_IFACE,
                                        "Inhibit");
    if (!call) return;

    dbus_message_append_args(call,
        DBUS_TYPE_STRING, &app_name,
        DBUS_TYPE_STRING, &reason,
        DBUS_TYPE_INVALID);

    reply = dbus_connection_send_with_reply_and_block(s_conn, call,
                DBUS_TIMEOUT_USE_DEFAULT, &err);
    dbus_message_unref(call);

    if (!reply) {
        fprintf(stderr, "[caffeine] Inhibit failed: %s\n", err.message);
        dbus_error_free(&err);
        return;
    }

    dbus_message_get_args(reply, &err,
        DBUS_TYPE_UINT32, &s_ss_cookie,
        DBUS_TYPE_INVALID);
    dbus_message_unref(reply);
}

static void caffeine_disable(void)
{
    if (s_ss_cookie == 0) return;

    DBusMessage *call;
    DBusError err = DBUS_ERROR_INIT;
    dbus_uint32_t cookie = s_ss_cookie;

    call = dbus_message_new_method_call(SS_SERVICE, SS_PATH, SS_IFACE,
                                        "UnInhibit");
    if (!call) return;

    dbus_message_append_args(call,
        DBUS_TYPE_UINT32, &cookie,
        DBUS_TYPE_INVALID);

    dbus_connection_send_with_reply_and_block(s_conn, call,
        DBUS_TIMEOUT_USE_DEFAULT, &err);
    dbus_message_unref(call);

    if (dbus_error_is_set(&err)) {
        fprintf(stderr, "[caffeine] UnInhibit failed: %s\n", err.message);
        dbus_error_free(&err);
    }

    s_ss_cookie = 0;
}

/* ──────────────────────────────────────────────
 * Update tooltip via SNI NewToolTip signal
 * ────────────────────────────────────────────── */
/* Forward declaration */
static void emit_new_tooltip_signal(void)
{
    DBusMessage *msg = dbus_message_new_signal(SNI_PATH, SNI_IFACE, "NewToolTip");
    if (msg) {
        dbus_connection_send(s_conn, msg, NULL);
        dbus_message_unref(msg);
    }
}

/* ──────────────────────────────────────────────
 * Toggle caffeine on/off
 * ────────────────────────────────────────────── */
static void toggle_caffeine(void)
{
    s_caffeine_on = !s_caffeine_on;
    if (s_caffeine_on)
        caffeine_enable();
    else
        caffeine_disable();

    refresh_icon();

    printf("[caffeine] Caffeine %s  cookie=%u\n",
           s_caffeine_on ? "ON" : "OFF", s_ss_cookie);
    fflush(stdout);
}

/* ──────────────────────────────────────────────
 * Signal handler for clean shutdown
 * ────────────────────────────────────────────── */
static void handle_signal(int sig)
{
    (void)sig;
    s_running = 0;
}

/* ──────────────────────────────────────────────
 * Emit org.kde.StatusNotifierItem.NewIcon
 * ────────────────────────────────────────────── */
static void emit_new_icon_signal(void)
{
    DBusMessage *msg = dbus_message_new_signal(SNI_PATH, SNI_IFACE, "NewIcon");
    if (msg) {
        dbus_connection_send(s_conn, msg, NULL);
        dbus_message_unref(msg);
    }
}

/* ──────────────────────────────────────────────
 * Helper: send a D-Bus signal on our custom interface
 * ────────────────────────────────────────────── */
static void emit_click_signal(const char *reason)
{
    DBusMessage *msg = dbus_message_new_signal(SNI_PATH, APP_IFACE, APP_SIGNAL);
    if (!msg) {
        fprintf(stderr, "Error: cannot create signal message\n");
        return;
    }

    DBusMessageIter iter, sub;
    dbus_message_iter_init_append(msg, &iter);

    /* Append reason string */
    const char *s = reason;
    dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &s);

    /* Append click count */
    dbus_message_iter_append_basic(&iter, DBUS_TYPE_INT32, &s_click_count);

    /* Append a unix timestamp */
    dbus_uint64_t now = (dbus_uint64_t)time(NULL);
    dbus_message_iter_append_basic(&iter, DBUS_TYPE_UINT64, &now);

    if (!dbus_connection_send(s_conn, msg, NULL))
        fprintf(stderr, "Error: cannot send signal\n");

    dbus_message_unref(msg);
}

/* ──────────────────────────────────────────────
 * Build the introspection XML for our object
 * ────────────────────────────────────────────── */
static const char *get_introspection_xml(void)
{
    return
        DBUS_INTROSPECT_1_0_XML_DOCTYPE_DECL_NODE
        "<node>\n"
        "  <interface name=\"org.freedesktop.DBus.Introspectable\">\n"
        "    <method name=\"Introspect\">\n"
        "      <arg name=\"data\" type=\"s\" direction=\"out\"/>\n"
        "    </method>\n"
        "  </interface>\n"

        "  <interface name=\"org.freedesktop.DBus.Properties\">\n"
        "    <method name=\"Get\">\n"
        "      <arg name=\"interface\" type=\"s\" direction=\"in\"/>\n"
        "      <arg name=\"property\"  type=\"s\" direction=\"in\"/>\n"
        "      <arg name=\"value\"     type=\"v\" direction=\"out\"/>\n"
        "    </method>\n"
        "    <method name=\"GetAll\">\n"
        "      <arg name=\"interface\" type=\"s\" direction=\"in\"/>\n"
        "      <arg name=\"values\"    type=\"a{sv}\" direction=\"out\"/>\n"
        "    </method>\n"
        "  </interface>\n"

        "  <interface name=\"" SNI_IFACE "\">\n"
        "    <property name=\"Category\"    type=\"s\" access=\"read\"/>\n"
        "    <property name=\"Id\"          type=\"s\" access=\"read\"/>\n"
        "    <property name=\"Title\"       type=\"s\" access=\"read\"/>\n"
        "    <property name=\"Status\"      type=\"s\" access=\"read\"/>\n"
        "    <property name=\"WindowId\"    type=\"i\" access=\"read\"/>\n"
        "    <property name=\"IconName\"    type=\"s\" access=\"read\"/>\n"
        "    <property name=\"IconPixmap\"  type=\"a(iiay)\" access=\"read\"/>\n"
        "    <property name=\"ItemIsMenu\"  type=\"b\" access=\"read\"/>\n"
        "    <property name=\"Menu\"        type=\"o\" access=\"read\"/>\n"

        "    <method name=\"ContextMenu\">\n"
        "      <arg name=\"x\" type=\"i\" direction=\"in\"/>\n"
        "      <arg name=\"y\" type=\"i\" direction=\"in\"/>\n"
        "    </method>\n"
        "    <method name=\"Activate\">\n"
        "      <arg name=\"x\" type=\"i\" direction=\"in\"/>\n"
        "      <arg name=\"y\" type=\"i\" direction=\"in\"/>\n"
        "    </method>\n"
        "    <property name=\"ToolTip\" type=\"(sa(iiay)ss)\" access=\"read\"/>\n"

        "    <signal name=\"NewIcon\"/>\n"
        "    <signal name=\"NewToolTip\"/>\n"
        "    <signal name=\"NewStatus\"/>\n"
        "  </interface>\n"

        "  <interface name=\"" APP_IFACE "\">\n"
        "    <signal name=\"" APP_SIGNAL "\">\n"
        "      <arg name=\"reason\" type=\"s\"/>\n"
        "      <arg name=\"count\"  type=\"i\"/>\n"
        "      <arg name=\"time\"   type=\"t\"/>\n"
        "    </signal>\n"
        "  </interface>\n"
        "</node>\n";
}

/* ──────────────────────────────────────────────
 * Encode a 22x22 ARGB-BE buffer into the
 * a(iiay) array format the SNI spec demands.
 * Returns a new message iter containing the array.
 * ────────────────────────────────────────────── */
static dbus_bool_t append_icon_pixmap(DBusMessageIter *iter)
{
    const int w = ICON_W, h = ICON_H;
    const int total_bytes = w * h * 4;

    /* Build a struct (iiay) — width, height, array-of-byte */
    DBusMessageIter array, struct_iter, byte_array;
    dbus_int32_t w32 = w, h32 = h;

    /* a(iiay) → array of struct */
    if (!dbus_message_iter_open_container(iter, DBUS_TYPE_ARRAY,
            "(iiay)", &array))
        return FALSE;

    /* Open one struct */
    if (!dbus_message_iter_open_container(&array, DBUS_TYPE_STRUCT,
            NULL, &struct_iter)) {
        dbus_message_iter_abandon_container(iter, &array);
        return FALSE;
    }

    /* width (int32) */
    dbus_message_iter_append_basic(&struct_iter, DBUS_TYPE_INT32, &w32);
    /* height (int32) */
    dbus_message_iter_append_basic(&struct_iter, DBUS_TYPE_INT32, &h32);

    /* pixel data (array of byte) */
    if (!dbus_message_iter_open_container(&struct_iter, DBUS_TYPE_ARRAY,
            DBUS_TYPE_BYTE_AS_STRING, &byte_array)) {
        dbus_message_iter_abandon_container(&array, &struct_iter);
        dbus_message_iter_abandon_container(iter, &array);
        return FALSE;
    }

    /* Append bytes one by one */
    int i;
    for (i = 0; i < total_bytes; i++) {
        unsigned char b = s_icon_data[s_caffeine_on][s_dark_theme][i];
        if (!dbus_message_iter_append_basic(&byte_array, DBUS_TYPE_BYTE, &b)) {
            dbus_message_iter_abandon_container(&struct_iter, &byte_array);
            dbus_message_iter_abandon_container(&array, &struct_iter);
            dbus_message_iter_abandon_container(iter, &array);
            return FALSE;
        }
    }

    if (!dbus_message_iter_close_container(&struct_iter, &byte_array)) {
        dbus_message_iter_abandon_container(&array, &struct_iter);
        dbus_message_iter_abandon_container(iter, &array);
        return FALSE;
    }
    if (!dbus_message_iter_close_container(&array, &struct_iter)) {
        dbus_message_iter_abandon_container(iter, &array);
        return FALSE;
    }
    if (!dbus_message_iter_close_container(iter, &array))
        return FALSE;

    return TRUE;
}

/* ──────────────────────────────────────────────
 * Handle org.freedesktop.DBus.Properties.Get
 * ────────────────────────────────────────────── */
static dbus_bool_t handle_properties_get(DBusMessage *msg,
                                         DBusMessage **reply)
{
    DBusMessageIter args, sub;
    const char *iface = NULL, *prop = NULL;

    dbus_message_iter_init(msg, &args);
    if (dbus_message_iter_get_arg_type(&args) != DBUS_TYPE_STRING)
        return FALSE;
    dbus_message_iter_get_basic(&args, &iface);
    dbus_message_iter_next(&args);
    if (dbus_message_iter_get_arg_type(&args) != DBUS_TYPE_STRING)
        return FALSE;
    dbus_message_iter_get_basic(&args, &prop);

    if (strcmp(iface, SNI_IFACE) != 0)
        return FALSE;

    /* Determine the value type signature before opening the variant */
    const char *variant_sig = NULL;

    if (strcmp(prop, "Category") == 0)        variant_sig = DBUS_TYPE_STRING_AS_STRING;
    else if (strcmp(prop, "Id") == 0)          variant_sig = DBUS_TYPE_STRING_AS_STRING;
    else if (strcmp(prop, "Title") == 0)       variant_sig = DBUS_TYPE_STRING_AS_STRING;
    else if (strcmp(prop, "Status") == 0)      variant_sig = DBUS_TYPE_STRING_AS_STRING;
    else if (strcmp(prop, "WindowId") == 0)    variant_sig = DBUS_TYPE_INT32_AS_STRING;
    else if (strcmp(prop, "IconName") == 0)    variant_sig = DBUS_TYPE_STRING_AS_STRING;
    else if (strcmp(prop, "IconPixmap") == 0)  variant_sig = "a(iiay)";
    else if (strcmp(prop, "ItemIsMenu") == 0)  variant_sig = DBUS_TYPE_BOOLEAN_AS_STRING;
    else if (strcmp(prop, "Menu") == 0)        variant_sig = DBUS_TYPE_OBJECT_PATH_AS_STRING;
    else if (strcmp(prop, "ToolTip") == 0)     variant_sig = "(sa(iiay)ss)";

    if (!variant_sig)
        return FALSE;

    *reply = dbus_message_new_method_return(msg);
    if (!*reply) return FALSE;

    dbus_message_iter_init_append(*reply, &sub);

    /* Wrap the value in a variant */
    DBusMessageIter variant;
    dbus_message_iter_open_container(&sub, DBUS_TYPE_VARIANT,
        variant_sig, &variant);

    if (strcmp(prop, "Category") == 0) {
        const char *v = "ApplicationStatus";
        dbus_message_iter_append_basic(&variant, DBUS_TYPE_STRING, &v);
    } else if (strcmp(prop, "Id") == 0) {
        const char *v = APP_ID;
        dbus_message_iter_append_basic(&variant, DBUS_TYPE_STRING, &v);
    } else if (strcmp(prop, "Title") == 0) {
        const char *v = APP_NAME;
        dbus_message_iter_append_basic(&variant, DBUS_TYPE_STRING, &v);
    } else if (strcmp(prop, "Status") == 0) {
        const char *v = "Active";
        dbus_message_iter_append_basic(&variant, DBUS_TYPE_STRING, &v);
    } else if (strcmp(prop, "WindowId") == 0) {
        dbus_int32_t v = 0;
        dbus_message_iter_append_basic(&variant, DBUS_TYPE_INT32, &v);
    } else if (strcmp(prop, "IconName") == 0) {
        const char *v = "";
        dbus_message_iter_append_basic(&variant, DBUS_TYPE_STRING, &v);
    } else if (strcmp(prop, "IconPixmap") == 0) {
        append_icon_pixmap(&variant);
    } else if (strcmp(prop, "ItemIsMenu") == 0) {
        dbus_bool_t v = FALSE;
        dbus_message_iter_append_basic(&variant, DBUS_TYPE_BOOLEAN, &v);
    } else if (strcmp(prop, "Menu") == 0) {
        const char *v = "/NO_DBUSMENU";
        dbus_message_iter_append_basic(&variant, DBUS_TYPE_OBJECT_PATH, &v);
    } else if (strcmp(prop, "ToolTip") == 0) {
        /* ToolTip: (sa(iiay)ss) — icon name, icon pixmap array, title, body */
        DBusMessageIter tt_struct, tt_empty_array;
        const char *tt_title = s_caffeine_on ? "Caffeine ON — 已阻止息屏" : "Caffeine OFF — 正常";
        const char *tt_body  = "";
        const char *tt_icon  = "";
        dbus_message_iter_open_container(&variant, DBUS_TYPE_STRUCT,
            NULL, &tt_struct);
        dbus_message_iter_append_basic(&tt_struct, DBUS_TYPE_STRING, &tt_icon);
        dbus_message_iter_open_container(&tt_struct, DBUS_TYPE_ARRAY,
            "(iiay)", &tt_empty_array);
        dbus_message_iter_close_container(&tt_struct, &tt_empty_array);
        dbus_message_iter_append_basic(&tt_struct, DBUS_TYPE_STRING, &tt_title);
        dbus_message_iter_append_basic(&tt_struct, DBUS_TYPE_STRING, &tt_body);
        dbus_message_iter_close_container(&variant, &tt_struct);
    } else {
        dbus_message_unref(*reply);
        *reply = NULL;
        return FALSE;
    }

    dbus_message_iter_close_container(&sub, &variant);
    return TRUE;
}

/* ──────────────────────────────────────────────
 * Handle org.freedesktop.DBus.Properties.GetAll
 * ────────────────────────────────────────────── */
static dbus_bool_t handle_properties_get_all(DBusMessage *msg,
                                            DBusMessage **reply)
{
    DBusMessageIter args, arr, sub;
    const char *iface = NULL;

    dbus_message_iter_init(msg, &args);
    if (dbus_message_iter_get_arg_type(&args) != DBUS_TYPE_STRING)
        return FALSE;
    dbus_message_iter_get_basic(&args, &iface);

    if (strcmp(iface, SNI_IFACE) != 0)
        return FALSE;

    *reply = dbus_message_new_method_return(msg);
    if (!*reply) return FALSE;

    dbus_message_iter_init_append(*reply, &sub);
    dbus_message_iter_open_container(&sub, DBUS_TYPE_ARRAY,
        "{sv}", &arr);

#define APPEND_DICT_ENTRY_STRING(n, v) do {                            \
    DBusMessageIter _dentry, _dvar;                                    \
    const char *_name = (n);                                           \
    const char *_val  = (v);                                           \
    dbus_message_iter_open_container(&arr, DBUS_TYPE_DICT_ENTRY,       \
        NULL, &_dentry);                                               \
    dbus_message_iter_append_basic(&_dentry, DBUS_TYPE_STRING, &_name);\
    dbus_message_iter_open_container(&_dentry, DBUS_TYPE_VARIANT,      \
        DBUS_TYPE_STRING_AS_STRING, &_dvar);                           \
    dbus_message_iter_append_basic(&_dvar, DBUS_TYPE_STRING, &_val);   \
    dbus_message_iter_close_container(&_dentry, &_dvar);               \
    dbus_message_iter_close_container(&arr, &_dentry);                 \
} while(0)

#define APPEND_DICT_ENTRY_INT32(n, v) do {                             \
    DBusMessageIter _dentry, _dvar;                                    \
    const char *_name = (n);                                           \
    dbus_int32_t _val = (v);                                           \
    dbus_message_iter_open_container(&arr, DBUS_TYPE_DICT_ENTRY,       \
        NULL, &_dentry);                                               \
    dbus_message_iter_append_basic(&_dentry, DBUS_TYPE_STRING, &_name);\
    dbus_message_iter_open_container(&_dentry, DBUS_TYPE_VARIANT,      \
        DBUS_TYPE_INT32_AS_STRING, &_dvar);                            \
    dbus_message_iter_append_basic(&_dvar, DBUS_TYPE_INT32, &_val);    \
    dbus_message_iter_close_container(&_dentry, &_dvar);               \
    dbus_message_iter_close_container(&arr, &_dentry);                 \
} while(0)

#define APPEND_DICT_ENTRY_BOOL(n, v) do {                              \
    DBusMessageIter _dentry, _dvar;                                    \
    const char *_name = (n);                                           \
    dbus_bool_t _val = (v);                                            \
    dbus_message_iter_open_container(&arr, DBUS_TYPE_DICT_ENTRY,       \
        NULL, &_dentry);                                               \
    dbus_message_iter_append_basic(&_dentry, DBUS_TYPE_STRING, &_name);\
    dbus_message_iter_open_container(&_dentry, DBUS_TYPE_VARIANT,      \
        DBUS_TYPE_BOOLEAN_AS_STRING, &_dvar);                          \
    dbus_message_iter_append_basic(&_dvar, DBUS_TYPE_BOOLEAN, &_val);  \
    dbus_message_iter_close_container(&_dentry, &_dvar);               \
    dbus_message_iter_close_container(&arr, &_dentry);                 \
} while(0)

    APPEND_DICT_ENTRY_STRING("Category",    "ApplicationStatus");
    APPEND_DICT_ENTRY_STRING("Id",          APP_ID);
    APPEND_DICT_ENTRY_STRING("Title",       APP_NAME);
    APPEND_DICT_ENTRY_STRING("Status",      "Active");
    APPEND_DICT_ENTRY_INT32( "WindowId",    0);
    APPEND_DICT_ENTRY_STRING("IconName",    "");

    /* IconPixmap - needs special handling (array of struct) */
    {
        DBusMessageIter _dentry, _dvar;
        const char *_pname = "IconPixmap";
        dbus_message_iter_open_container(&arr, DBUS_TYPE_DICT_ENTRY,
            NULL, &_dentry);
        dbus_message_iter_append_basic(&_dentry, DBUS_TYPE_STRING, &_pname);
        dbus_message_iter_open_container(&_dentry, DBUS_TYPE_VARIANT,
            "a(iiay)", &_dvar);
        append_icon_pixmap(&_dvar);
        dbus_message_iter_close_container(&_dentry, &_dvar);
        dbus_message_iter_close_container(&arr, &_dentry);
    }

    APPEND_DICT_ENTRY_BOOL(  "ItemIsMenu",  FALSE);
    APPEND_DICT_ENTRY_STRING("Menu",        "/NO_DBUSMENU");

    /* ToolTip */
    {
        DBusMessageIter _dentry, _dvar, _tt_struct, _tt_empty;
        const char *_pname = "ToolTip";
        const char *_tt_icon = "";
        const char *_tt_title = s_caffeine_on ? "Caffeine ON — 已阻止息屏" : "Caffeine OFF — 正常";
        const char *_tt_body  = "";
        dbus_message_iter_open_container(&arr, DBUS_TYPE_DICT_ENTRY,
            NULL, &_dentry);
        dbus_message_iter_append_basic(&_dentry, DBUS_TYPE_STRING, &_pname);
        dbus_message_iter_open_container(&_dentry, DBUS_TYPE_VARIANT,
            "(sa(iiay)ss)", &_dvar);
        dbus_message_iter_open_container(&_dvar, DBUS_TYPE_STRUCT,
            NULL, &_tt_struct);
        dbus_message_iter_append_basic(&_tt_struct, DBUS_TYPE_STRING, &_tt_icon);
        dbus_message_iter_open_container(&_tt_struct, DBUS_TYPE_ARRAY,
            "(iiay)", &_tt_empty);
        dbus_message_iter_close_container(&_tt_struct, &_tt_empty);
        dbus_message_iter_append_basic(&_tt_struct, DBUS_TYPE_STRING, &_tt_title);
        dbus_message_iter_append_basic(&_tt_struct, DBUS_TYPE_STRING, &_tt_body);
        dbus_message_iter_close_container(&_dvar, &_tt_struct);
        dbus_message_iter_close_container(&_dentry, &_dvar);
        dbus_message_iter_close_container(&arr, &_dentry);
    }

    dbus_message_iter_close_container(&sub, &arr);

    return TRUE;
}

/* ──────────────────────────────────────────────
 * D-Bus filter: catch SettingChanged from portal
 * ────────────────────────────────────────────── */
static DBusHandlerResult
filter_message(DBusConnection *connection,
              DBusMessage    *msg,
              void           *user_data)
{
    (void)connection;
    (void)user_data;

    if (dbus_message_is_signal(msg, PORTAL_IFACE, "SettingChanged") ||
        dbus_message_is_signal(msg, "org.freedesktop.impl.portal.Settings",
                               "SettingChanged")) {
        int new_dark = query_color_scheme();
        if (new_dark != s_dark_theme) {
            s_dark_theme = new_dark;
            printf("[caffeine] Theme changed to %s\n",
                   s_dark_theme ? "dark" : "light");
            fflush(stdout);
            refresh_icon();
        }
        return DBUS_HANDLER_RESULT_HANDLED;
    }

    return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
}

/* ──────────────────────────────────────────────
 * D-Bus object path message handler
 * ────────────────────────────────────────────── */
static DBusHandlerResult
object_message_handler(DBusConnection *conn,
                       DBusMessage    *msg,
                       void           *user_data)
{
    (void)conn;
    (void)user_data;

    const char *iface  = dbus_message_get_interface(msg);
    const char *member = dbus_message_get_member(msg);

    if (!iface || !member)
        return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;

    /* ── Introspect ── */
    if (strcmp(iface, DBUS_INTERFACE_INTROSPECTABLE) == 0 &&
        strcmp(member, "Introspect") == 0) {
        DBusMessage *reply = dbus_message_new_method_return(msg);
        if (!reply) return DBUS_HANDLER_RESULT_NEED_MEMORY;

        const char *xml = get_introspection_xml();
        DBusMessageIter iter;
        dbus_message_iter_init_append(reply, &iter);
        dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &xml);

        dbus_connection_send(conn, reply, NULL);
        dbus_message_unref(reply);
        return DBUS_HANDLER_RESULT_HANDLED;
    }

    /* ── Properties ── */
    if (strcmp(iface, DBUS_INTERFACE_PROPERTIES) == 0) {
        DBusMessage *reply = NULL;
        dbus_bool_t ok = FALSE;

        if (strcmp(member, "Get") == 0)
            ok = handle_properties_get(msg, &reply);
        else if (strcmp(member, "GetAll") == 0)
            ok = handle_properties_get_all(msg, &reply);

        if (ok && reply) {
            dbus_connection_send(conn, reply, NULL);
            dbus_message_unref(reply);
            return DBUS_HANDLER_RESULT_HANDLED;
        }

        /* Return an error if we can't handle it */
        if (!ok) {
            DBusMessage *err = dbus_message_new_error(msg,
                DBUS_ERROR_INVALID_ARGS,
                "Unknown property or interface");
            if (err) {
                dbus_connection_send(conn, err, NULL);
                dbus_message_unref(err);
            }
            return DBUS_HANDLER_RESULT_HANDLED;
        }
    }

    /* ── SNI methods ── */
    if (strcmp(iface, SNI_IFACE) == 0) {
        if (strcmp(member, "Activate") == 0) {
            DBusMessage *reply = dbus_message_new_method_return(msg);
            if (reply) {
                dbus_connection_send(conn, reply, NULL);
                dbus_message_unref(reply);
            }
            s_click_count++;
            toggle_caffeine();
            printf("[caffeine] Activate (left click) #%d\n", s_click_count);
            fflush(stdout);
            emit_click_signal("activate");
        } else if (strcmp(member, "ContextMenu") == 0) {
            DBusMessage *reply = dbus_message_new_method_return(msg);
            if (reply) {
                dbus_connection_send(conn, reply, NULL);
                dbus_message_unref(reply);
            }
            s_click_count++;
            printf("[caffeine] ContextMenu (right click) #%d\n", s_click_count);
            fflush(stdout);
            emit_click_signal("context-menu");

            /* Double right-click within 400ms → exit */
            struct timespec now;
            clock_gettime(CLOCK_MONOTONIC, &now);
            long ms = (now.tv_sec - s_last_right_click.tv_sec) * 1000
                     + (now.tv_nsec - s_last_right_click.tv_nsec) / 1000000;
            if (ms > 0 && ms < 400) {
                printf("[caffeine] Double right-click detected, exiting...\n");
                fflush(stdout);
                s_running = 0;
            }
            s_last_right_click = now;
        } else {
            /* Unknown method — send a proper error */
            DBusMessage *err = dbus_message_new_error(msg,
                "org.freedesktop.DBus.Error.UnknownMethod",
                "Method not implemented");
            if (err) {
                dbus_connection_send(conn, err, NULL);
                dbus_message_unref(err);
            }
        }
        return DBUS_HANDLER_RESULT_HANDLED;
    }

    return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
}

/* ──────────────────────────────────────────────
 * Object path vtable for the SNI object
 * ────────────────────────────────────────────── */
static DBusObjectPathVTable s_vtable = {
    .message_function = object_message_handler,
    .unregister_function = NULL,
};

/* ──────────────────────────────────────────────
 * Register with the StatusNotifierWatcher
 * ────────────────────────────────────────────── */
static dbus_bool_t register_with_watcher(DBusConnection *conn)
{
    DBusMessage *call;
    DBusMessage *reply;
    DBusError err = DBUS_ERROR_INIT;
    const char *bus_name = dbus_bus_get_unique_name(conn);

    if (!bus_name) {
        fprintf(stderr, "Error: cannot get unique bus name\n");
        return FALSE;
    }

    printf("[sni-tray] Registering with watcher, bus name: %s\n", bus_name);
    fflush(stdout);

    call = dbus_message_new_method_call(
        WATCHER_SERVICE, WATCHER_PATH, WATCHER_IFACE,
        "RegisterStatusNotifierItem");
    if (!call) {
        fprintf(stderr, "Error: cannot create method call\n");
        return FALSE;
    }

    dbus_message_append_args(call,
        DBUS_TYPE_STRING, &bus_name,
        DBUS_TYPE_INVALID);

    reply = dbus_connection_send_with_reply_and_block(conn, call,
        DBUS_TIMEOUT_USE_DEFAULT, &err);
    dbus_message_unref(call);

    if (!reply) {
        fprintf(stderr, "[caffeine] Warning: Registration with watcher failed: %s\n",
                err.message);
        dbus_error_free(&err);
        /* Non-fatal: some hosts poll us, or we can retry later */
        return FALSE;
    }

    dbus_message_unref(reply);
    printf("[caffeine] Registered successfully with StatusNotifierWatcher\n");
    fflush(stdout);
    return TRUE;
}

/* ──────────────────────────────────────────────
 * Main
 * ────────────────────────────────────────────── */
int main(void)
{
    DBusError err;
    DBusError init_err;
    int ret = 1;

    signal(SIGINT,  handle_signal);
    signal(SIGTERM, handle_signal);

    printf("=== Caffeine Tray ===\n");
    printf("PID: %d\n", getpid());
    printf("Registering StatusNotifierItem on D-Bus...\n");
    fflush(stdout);

    /* ── Connect to session bus ── */
    dbus_error_init(&err);
    s_conn = dbus_bus_get(DBUS_BUS_SESSION, &err);
    if (!s_conn) {
        fprintf(stderr, "Error: cannot connect to session bus: %s\n",
                err.message);
        dbus_error_free(&err);
        goto out;
    }

    /* ── Request a well-known name (optional, but helps debugging) ── */
    {
        char name_buf[256];
        snprintf(name_buf, sizeof(name_buf),
                 "org.kde.StatusNotifierItem-%d-1", getpid());
        /* Note: bus name follows StatusNotifierItem convention for host discovery */
        dbus_error_init(&init_err);
        int r = dbus_bus_request_name(s_conn, name_buf,
            DBUS_NAME_FLAG_DO_NOT_QUEUE, &init_err);
        if (r == DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER)
            printf("[caffeine] Bus name: %s\n", name_buf);
        else if (r == DBUS_REQUEST_NAME_REPLY_EXISTS)
            printf("[sni-tray] Bus name %s already taken\n", name_buf);
        else if (dbus_error_is_set(&init_err))
            fprintf(stderr, "[caffeine] Warning: name request: %s\n", init_err.message);
        dbus_error_free(&init_err);
    }

    /* ── Register object path ── */
    if (!dbus_connection_try_register_object_path(s_conn, SNI_PATH,
            &s_vtable, NULL, &init_err)) {
        fprintf(stderr, "Error: cannot register object path: %s\n",
                init_err.message);
        dbus_error_free(&init_err);
        goto out;
    }
    printf("[caffeine] Object path registered: %s\n", SNI_PATH);

    /* ── Query initial color-scheme ── */
    s_dark_theme = query_color_scheme();
    printf("[caffeine] Color scheme: %s\n",
           s_dark_theme ? "dark" : "light");

    /* ── Listen for theme changes via portal ── */
    if (!dbus_connection_add_filter(s_conn, filter_message, NULL, NULL)) {
        fprintf(stderr, "Warning: cannot add D-Bus filter\n");
    }
    {
        DBusError m_err = DBUS_ERROR_INIT;
        const char *rule = "type='signal',"
            "interface='" PORTAL_IFACE "',"
            "member='SettingChanged'";
        dbus_bus_add_match(s_conn, rule, &m_err);
        if (dbus_error_is_set(&m_err)) {
            fprintf(stderr, "Warning: add match failed: %s\n", m_err.message);
            dbus_error_free(&m_err);
        }
    }

    /* ── Register with StatusNotifierWatcher ── */
    register_with_watcher(s_conn);

    printf("\n--- Ready ---\n");
    printf("Click the tray icon to see events here.\n");
    printf("Listen for the '%s' signal on interface '%s'.\n",
           APP_SIGNAL, APP_IFACE);
    printf("Press Ctrl+C to exit.\n\n");
    fflush(stdout);

    /* ── Main loop ── */
    while (s_running) {
        /* Process D-Bus messages (block up to 200ms) */
        if (!dbus_connection_read_write_dispatch(s_conn, 200)) {
            fprintf(stderr, "Error: D-Bus connection disconnected\n");
            break;
        }
    }

    printf("\n[caffeine] Shutting down...\n");
    fflush(stdout);
    caffeine_disable();
    ret = 0;

out:
    if (s_conn) {
        dbus_connection_unregister_object_path(s_conn, SNI_PATH);
        dbus_connection_unref(s_conn);
    }
    return ret;
}
