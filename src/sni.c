/*
 * sni.c — StatusNotifierItem D-Bus protocol implementation
 */

#include "sni.h"
#include "common.h"
#include "icon.h"

#include <stdio.h>
#include <string.h>
#include <dbus/dbus.h>

/* ──────────────────────────────────────────────
 * Introspection XML
 * ────────────────────────────────────────────── */
const char *sni_get_introspection_xml(void) {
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
 * Signal emitters
 * ────────────────────────────────────────────── */
void sni_emit_new_icon(void) {
    DBusMessage *msg = dbus_message_new_signal(SNI_PATH, SNI_IFACE, "NewIcon");
    if (msg) {
        dbus_connection_send(g_conn, msg, NULL);
        dbus_message_unref(msg);
    }
}

void sni_emit_new_tooltip(void) {
    DBusMessage *msg = dbus_message_new_signal(SNI_PATH, SNI_IFACE, "NewToolTip");
    if (msg) {
        dbus_connection_send(g_conn, msg, NULL);
        dbus_message_unref(msg);
    }
}

/* ──────────────────────────────────────────────
 * Handle org.freedesktop.DBus.Properties.Get
 * ────────────────────────────────────────────── */
static dbus_bool_t handle_properties_get(DBusMessage *msg,
                                         DBusMessage **reply) {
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

    const char *variant_sig = NULL;

    if (strcmp(prop, "Category") == 0) variant_sig = DBUS_TYPE_STRING_AS_STRING;
    else if (strcmp(prop, "Id") == 0) variant_sig = DBUS_TYPE_STRING_AS_STRING;
    else if (strcmp(prop, "Title") == 0) variant_sig = DBUS_TYPE_STRING_AS_STRING;
    else if (strcmp(prop, "Status") == 0) variant_sig = DBUS_TYPE_STRING_AS_STRING;
    else if (strcmp(prop, "WindowId") == 0) variant_sig = DBUS_TYPE_INT32_AS_STRING;
    else if (strcmp(prop, "IconName") == 0) variant_sig = DBUS_TYPE_STRING_AS_STRING;
    else if (strcmp(prop, "IconPixmap") == 0) variant_sig = "a(iiay)";
    else if (strcmp(prop, "ItemIsMenu") == 0) variant_sig = DBUS_TYPE_BOOLEAN_AS_STRING;
    else if (strcmp(prop, "Menu") == 0) variant_sig = DBUS_TYPE_OBJECT_PATH_AS_STRING;
    else if (strcmp(prop, "ToolTip") == 0) variant_sig = "(sa(iiay)ss)";

    if (!variant_sig)
        return FALSE;

    *reply = dbus_message_new_method_return(msg);
    if (!*reply) return FALSE;

    dbus_message_iter_init_append(*reply, &sub);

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
        icon_append_pixmap(&variant);
    } else if (strcmp(prop, "ItemIsMenu") == 0) {
        dbus_bool_t v = FALSE;
        dbus_message_iter_append_basic(&variant, DBUS_TYPE_BOOLEAN, &v);
    } else if (strcmp(prop, "Menu") == 0) {
        const char *v = "/NO_DBUSMENU";
        dbus_message_iter_append_basic(&variant, DBUS_TYPE_OBJECT_PATH, &v);
    } else if (strcmp(prop, "ToolTip") == 0) {
        DBusMessageIter tt_struct, tt_empty_array;
        const char *tt_title = g_caffeine_on ? "Caffeine ON — 已阻止息屏" : "Caffeine OFF — 正常";
        const char *tt_body = "";
        const char *tt_icon = "";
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
                                             DBusMessage **reply) {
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

    APPEND_DICT_ENTRY_STRING("Category", "ApplicationStatus");
    APPEND_DICT_ENTRY_STRING("Id", APP_ID);
    APPEND_DICT_ENTRY_STRING("Title", APP_NAME);
    APPEND_DICT_ENTRY_STRING("Status", "Active");
    APPEND_DICT_ENTRY_INT32("WindowId", 0);
    APPEND_DICT_ENTRY_STRING("IconName", "");

    /* IconPixmap */
    {
        DBusMessageIter _dentry, _dvar;
        const char *_pname = "IconPixmap";
        dbus_message_iter_open_container(&arr, DBUS_TYPE_DICT_ENTRY,
                                         NULL, &_dentry);
        dbus_message_iter_append_basic(&_dentry, DBUS_TYPE_STRING, &_pname);
        dbus_message_iter_open_container(&_dentry, DBUS_TYPE_VARIANT,
                                         "a(iiay)", &_dvar);
        icon_append_pixmap(&_dvar);
        dbus_message_iter_close_container(&_dentry, &_dvar);
        dbus_message_iter_close_container(&arr, &_dentry);
    }

    APPEND_DICT_ENTRY_BOOL("ItemIsMenu", FALSE);
    APPEND_DICT_ENTRY_STRING("Menu", "/NO_DBUSMENU");

    /* ToolTip */
    {
        DBusMessageIter _dentry, _dvar, _tt_struct, _tt_empty;
        const char *_pname = "ToolTip";
        const char *_tt_icon = "";
        const char *_tt_title = g_caffeine_on ? "Caffeine ON — 已阻止息屏" : "Caffeine OFF — 正常";
        const char *_tt_body = "";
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

#undef APPEND_DICT_ENTRY_STRING
#undef APPEND_DICT_ENTRY_INT32
#undef APPEND_DICT_ENTRY_BOOL

    dbus_message_iter_close_container(&sub, &arr);

    return TRUE;
}

/* ──────────────────────────────────────────────
 * D-Bus object path message dispatcher
 * ────────────────────────────────────────────── */
SniDispatchResult sni_dispatch_message(DBusConnection *conn,
                                       DBusMessage *msg) {
    const char *iface = dbus_message_get_interface(msg);
    const char *member = dbus_message_get_member(msg);

    if (!iface || !member)
        return SNI_DISPATCH_NOT_OURS;

    /* ── Introspect ── */
    if (strcmp(iface, DBUS_INTERFACE_INTROSPECTABLE) == 0 &&
        strcmp(member, "Introspect") == 0) {
        DBusMessage *reply = dbus_message_new_method_return(msg);
        if (!reply) return SNI_DISPATCH_HANDLED;

        const char *xml = sni_get_introspection_xml();
        DBusMessageIter iter;
        dbus_message_iter_init_append(reply, &iter);
        dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &xml);

        dbus_connection_send(conn, reply, NULL);
        dbus_message_unref(reply);
        return SNI_DISPATCH_HANDLED;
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
            return SNI_DISPATCH_HANDLED;
        }

        if (!ok) {
            DBusMessage *err = dbus_message_new_error(msg,
                                                      DBUS_ERROR_INVALID_ARGS,
                                                      "Unknown property or interface");
            if (err) {
                dbus_connection_send(conn, err, NULL);
                dbus_message_unref(err);
            }
            return SNI_DISPATCH_HANDLED;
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
            return SNI_DISPATCH_ACTIVATE;
        } else if (strcmp(member, "ContextMenu") == 0) {
            DBusMessage *reply = dbus_message_new_method_return(msg);
            if (reply) {
                dbus_connection_send(conn, reply, NULL);
                dbus_message_unref(reply);
            }
            return SNI_DISPATCH_CONTEXT_MENU;
        } else {
            DBusMessage *err = dbus_message_new_error(msg,
                                                      "org.freedesktop.DBus.Error.UnknownMethod",
                                                      "Method not implemented");
            if (err) {
                dbus_connection_send(conn, err, NULL);
                dbus_message_unref(err);
            }
        }
        return SNI_DISPATCH_HANDLED;
    }

    return SNI_DISPATCH_NOT_OURS;
}

/* ──────────────────────────────────────────────
 * Register with the StatusNotifierWatcher
 * ────────────────────────────────────────────── */
dbus_bool_t sni_register(DBusConnection *conn) {
    DBusMessage *call;
    DBusMessage *reply;
    DBusError err = DBUS_ERROR_INIT;
    const char *bus_name = dbus_bus_get_unique_name(conn);

    if (!bus_name) {
        fprintf(stderr, "Error: cannot get unique bus name\n");
        return FALSE;
    }

    printf("[sni] Registering with watcher, bus name: %s\n", bus_name);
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
        fprintf(stderr, "[sni] Warning: Registration with watcher failed: %s\n",
                err.message);
        dbus_error_free(&err);
        return FALSE;
    }

    dbus_message_unref(reply);
    printf("[sni] Registered successfully with StatusNotifierWatcher\n");
    fflush(stdout);
    return TRUE;
}
