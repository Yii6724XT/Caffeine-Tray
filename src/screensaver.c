/*
 * screensaver.c — Screensaver inhibition via org.freedesktop.ScreenSaver
 */

#include "screensaver.h"
#include "common.h"

#include <stdio.h>
#include <dbus/dbus.h>

static dbus_uint32_t s_ss_cookie = 0;

void screensaver_inhibit(void) {
    DBusMessage *call, *reply;
    DBusError err = DBUS_ERROR_INIT;
    const char *app_name = APP_NAME;
    const char *reason = "Caffeine mode";

    call = dbus_message_new_method_call(SS_SERVICE, SS_PATH, SS_IFACE,
                                        "Inhibit");
    if (!call) return;

    dbus_message_append_args(call,
                             DBUS_TYPE_STRING, &app_name,
                             DBUS_TYPE_STRING, &reason,
                             DBUS_TYPE_INVALID);

    reply = dbus_connection_send_with_reply_and_block(g_conn, call,
                                                      DBUS_TIMEOUT_USE_DEFAULT, &err);
    dbus_message_unref(call);

    if (!reply) {
        fprintf(stderr, "[screensaver] Inhibit failed: %s\n", err.message);
        dbus_error_free(&err);
        return;
    }

    dbus_message_get_args(reply, &err,
                          DBUS_TYPE_UINT32, &s_ss_cookie,
                          DBUS_TYPE_INVALID);
    dbus_message_unref(reply);
}

void screensaver_uninhibit(void) {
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

    dbus_connection_send_with_reply_and_block(g_conn, call,
                                              DBUS_TIMEOUT_USE_DEFAULT, &err);
    dbus_message_unref(call);

    if (dbus_error_is_set(&err)) {
        fprintf(stderr, "[screensaver] UnInhibit failed: %s\n", err.message);
        dbus_error_free(&err);
    }

    s_ss_cookie = 0;
}
