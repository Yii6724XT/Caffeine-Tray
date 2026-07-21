/*
 * sni-tray.c — Minimal StatusNotifierItem system tray demo
 *
 * Statically links libdbus-1, embeds a 22x22 icon, registers on D-Bus,
 * and responds to mouse clicks by sending a custom D-Bus signal.
 *
 * Build:
 *   gcc -static -Os -flto \
 *       -I/tmp/dbus-dbus-1.16.2 \
 *       -I/usr/include/dbus-1.0 \
 *       -I/usr/lib64/dbus-1.0/include \
 *       sni-tray.c \
 *       /tmp/dbus-dbus-1.16.2/build-static/dbus/libdbus-1.a \
 *       -lpthread -lrt -ldl \
 *       -o sni-tray
 *
 * Strip:
 *   strip --strip-all sni-tray
 *
 * Run:
 *   ./sni-tray
 *
 * Prerequisites:
 *   - A D-Bus session bus (always present in a desktop session)
 *   - An SNI-compatible tray host (KDE Plasma, Waybar, sfwbar, etc.)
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
#define APP_NAME        "Minimal SNI Tray"
#define APP_ID          "sni-tray-demo"

#define SNI_IFACE       "org.kde.StatusNotifierItem"
#define SNI_PATH        "/StatusNotifierItem"
#define WATCHER_SERVICE "org.kde.StatusNotifierWatcher"
#define WATCHER_PATH    "/StatusNotifierWatcher"
#define WATCHER_IFACE   "org.kde.StatusNotifierWatcher"

/* Custom signal we emit on click */
#define APP_IFACE       "com.example.SniTray"
#define APP_SIGNAL      "TrayClicked"

/* ──────────────────────────────────────────────
 * Embedded 22x22 icon in ARGB big-endian format
 *
 * A simple green circle with a darker outline.
 * Generated offline: each pixel is 4 bytes A,R,G,B (big-endian).
 * ────────────────────────────────────────────── */
#define ICON_W 22
#define ICON_H 22

/* Two toggleable icons: index 0 = green, index 1 = blue */
static const unsigned char s_icon_data[2][ICON_W * ICON_H * 4] = {
    {
#include "icon_data.inc"
    },
    {
#include "icon_data2.inc"
    }
};
static int s_icon_index = 0;

/* ──────────────────────────────────────────────
 * Global state
 * ────────────────────────────────────────────── */
static DBusConnection *s_conn = NULL;
static volatile sig_atomic_t s_running = 1;
static int s_click_count = 0;
static struct timespec s_last_right_click = {0, 0};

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
        unsigned char b = s_icon_data[s_icon_index][i];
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

    dbus_message_iter_close_container(&sub, &arr);

    return TRUE;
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
            /* Toggle icon and notify host */
            s_icon_index = !s_icon_index;
            emit_new_icon_signal();
            printf("[sni-tray] Activate (left click) #%d  icon=%s\n",
                   s_click_count, s_icon_index ? "blue" : "green");
            fflush(stdout);
            emit_click_signal("activate");
        } else if (strcmp(member, "ContextMenu") == 0) {
            DBusMessage *reply = dbus_message_new_method_return(msg);
            if (reply) {
                dbus_connection_send(conn, reply, NULL);
                dbus_message_unref(reply);
            }
            s_click_count++;
            printf("[sni-tray] ContextMenu (right click) #%d\n", s_click_count);
            fflush(stdout);
            emit_click_signal("context-menu");

            /* Double right-click within 400ms → exit */
            struct timespec now;
            clock_gettime(CLOCK_MONOTONIC, &now);
            long ms = (now.tv_sec - s_last_right_click.tv_sec) * 1000
                     + (now.tv_nsec - s_last_right_click.tv_nsec) / 1000000;
            if (ms > 0 && ms < 400) {
                printf("[sni-tray] Double right-click detected, exiting...\n");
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
        fprintf(stderr, "Warning: Registration with watcher failed: %s\n",
                err.message);
        dbus_error_free(&err);
        /* Non-fatal: some hosts poll us, or we can retry later */
        return FALSE;
    }

    dbus_message_unref(reply);
    printf("[sni-tray] Registered successfully with StatusNotifierWatcher\n");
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

    printf("=== " APP_NAME " ===\n");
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
        dbus_error_init(&init_err);
        int r = dbus_bus_request_name(s_conn, name_buf,
            DBUS_NAME_FLAG_DO_NOT_QUEUE, &init_err);
        if (r == DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER)
            printf("[sni-tray] Bus name: %s\n", name_buf);
        else if (r == DBUS_REQUEST_NAME_REPLY_EXISTS)
            printf("[sni-tray] Bus name %s already taken\n", name_buf);
        else if (dbus_error_is_set(&init_err))
            fprintf(stderr, "Warning: name request: %s\n", init_err.message);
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
    printf("[sni-tray] Object path registered: %s\n", SNI_PATH);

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

    printf("\n[sni-tray] Shutting down...\n");
    fflush(stdout);
    ret = 0;

out:
    if (s_conn) {
        dbus_connection_unregister_object_path(s_conn, SNI_PATH);
        dbus_connection_unref(s_conn);
    }
    return ret;
}
