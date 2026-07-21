/*
 * caffeine.c — Caffeine tray: inhibit screensaver via StatusNotifierItem
 *
 * Statically links libdbus-1, registers on D-Bus as a StatusNotifierItem.
 * Left-click toggles screensaver inhibition (Caffeine mode).
 */

#include "common.h"
#include "theme.h"
#include "screensaver.h"
#include "sni.h"

#include <stdio.h>
#include <unistd.h>
#include <signal.h>
#include <time.h>
#include <dbus/dbus.h>

/* ──────────────────────────────────────────────
 * Global state
 * ────────────────────────────────────────────── */
DBusConnection *g_conn = NULL;
volatile sig_atomic_t g_running = 1;
int g_caffeine_on = 0;
int g_dark_theme = 0;

static struct timespec s_last_right_click = {0, 0};

/* ──────────────────────────────────────────────
 * Signal handler for clean shutdown
 * ────────────────────────────────────────────── */
static void handle_signal(int sig) {
    (void) sig;
    g_running = 0;
}

/* ──────────────────────────────────────────────
 * Helper: send a D-Bus signal on our custom interface
 * ────────────────────────────────────────────── */
static void emit_click_signal(const char *reason) {
    DBusMessage *msg = dbus_message_new_signal(SNI_PATH, APP_IFACE, APP_SIGNAL);
    if (!msg) {
        fprintf(stderr, "[caffeine] Error: cannot create signal message\n");
        return;
    }

    DBusMessageIter iter;
    dbus_message_iter_init_append(msg, &iter);

    const char *s = reason;
    dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &s);

    const dbus_uint64_t now = (dbus_uint64_t) time(NULL);
    dbus_message_iter_append_basic(&iter, DBUS_TYPE_UINT64, &now);

    if (!dbus_connection_send(g_conn, msg, NULL))
        fprintf(stderr, "[caffeine] Error: cannot send signal\n");

    dbus_message_unref(msg);
}

/* ──────────────────────────────────────────────
 * Update icon and tooltip to match current state+theme
 * ────────────────────────────────────────────── */
static void refresh_icon(void) {
    sni_emit_new_icon();
    sni_emit_new_tooltip();
}

/* ──────────────────────────────────────────────
 * Toggle caffeine on/off
 * ────────────────────────────────────────────── */
static void toggle_caffeine(void) {
    g_caffeine_on = !g_caffeine_on;
    if (g_caffeine_on)
        screensaver_inhibit();
    else
        screensaver_uninhibit();

    refresh_icon();

    printf("[caffeine] Caffeine %s\n",
           g_caffeine_on ? "ON" : "OFF");
    fflush(stdout);
}

/* ──────────────────────────────────────────────
 * D-Bus filter: catch color-scheme changes
 * ────────────────────────────────────────────── */
static DBusHandlerResult
filter_message(DBusConnection *connection,
               DBusMessage *msg,
               void *user_data) {
    (void) connection;
    (void) user_data;

    ThemePreference new_pref;
    if (theme_parse_change_signal(msg, &new_pref)) {
        const int new_dark = (new_pref == THEME_DARK);
        if (new_dark != g_dark_theme) {
            g_dark_theme = new_dark;
            printf("[caffeine] Theme changed to %s\n",
                   g_dark_theme ? "dark" : "light");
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
                       DBusMessage *msg,
                       void *user_data) {
    (void) user_data;

    const SniDispatchResult r = sni_dispatch_message(conn, msg);

    switch (r) {
        case SNI_DISPATCH_ACTIVATE:
            toggle_caffeine();
            emit_click_signal("activate");
            return DBUS_HANDLER_RESULT_HANDLED;

        case SNI_DISPATCH_CONTEXT_MENU:
            emit_click_signal("context-menu");

            /* Double right-click within 400ms → exit */
            {
                struct timespec now;
                clock_gettime(CLOCK_MONOTONIC, &now);
                const long ms = (now.tv_sec - s_last_right_click.tv_sec) * 1000
                                + (now.tv_nsec - s_last_right_click.tv_nsec) / 1000000;
                if (ms > 0 && ms < 400) {
                    printf("Double right-click detected, exiting...\n");
                    fflush(stdout);
                    g_running = 0;
                } else {
                    printf("Right click again to exit.\n");
                    fflush(stdout);
                }
                s_last_right_click = now;
            }
            return DBUS_HANDLER_RESULT_HANDLED;

        case SNI_DISPATCH_HANDLED:
            return DBUS_HANDLER_RESULT_HANDLED;

        case SNI_DISPATCH_NOT_OURS:
        default:
            return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    }
}

static DBusObjectPathVTable s_vtable = {
    .message_function = object_message_handler,
    .unregister_function = NULL,
};

/* ──────────────────────────────────────────────
 * Main
 * ────────────────────────────────────────────── */
int main(void) {
    int ret = 1;

    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);

    printf("=== Caffeine Tray ===\n");
    printf("PID: %d\n", getpid());
    printf("Registering StatusNotifierItem on D-Bus...\n");
    fflush(stdout);

    /* ── Connect to session bus ── */
    DBusError err;
    dbus_error_init(&err);
    g_conn = dbus_bus_get(DBUS_BUS_SESSION, &err);
    if (!g_conn) {
        fprintf(stderr, "[caffeine] Error: cannot connect to session bus: %s\n",
                err.message);
        dbus_error_free(&err);
        goto out;
    }

    /* ── Request a well-known name (optional, but helps debugging) ── */
    {
        char name_buf[256];
        snprintf(name_buf, sizeof(name_buf),
                 "org.kde.StatusNotifierItem-%d-1", getpid());
        const int r = dbus_bus_request_name(g_conn, name_buf,
                                            DBUS_NAME_FLAG_DO_NOT_QUEUE, &err);
        if (r == DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER)
            printf("[caffeine] Bus name: %s\n", name_buf);
        else if (r == DBUS_REQUEST_NAME_REPLY_EXISTS)
            printf("[caffeine] Bus name %s already taken\n", name_buf);
        if (dbus_error_is_set(&err)) {
            fprintf(stderr, "[caffeine] Warning: name request: %s\n", err.message);
            dbus_error_free(&err);
        }
    }

    /* ── Register object path ── */
    if (!dbus_connection_try_register_object_path(g_conn, SNI_PATH,
                                                  &s_vtable, NULL, &err)) {
        fprintf(stderr, "[caffeine] Error: cannot register object path: %s\n",
                err.message);
        dbus_error_free(&err);
        goto out;
    }
    printf("[caffeine] Object path registered: %s\n", SNI_PATH);
    fflush(stdout);

    /* ── Query initial color-scheme ── */
    g_dark_theme = (theme_query(g_conn) == THEME_DARK);
    printf("[caffeine] Color scheme: %s\n",
           g_dark_theme ? "dark" : "light");
    fflush(stdout);

    /* ── Listen for theme changes via portal ── */
    if (!dbus_connection_add_filter(g_conn, filter_message, NULL, NULL)) {
        fprintf(stderr, "[caffeine] Warning: cannot add D-Bus filter\n");
    }
    theme_add_matches(g_conn);

    /* ── Register with StatusNotifierWatcher ── */
    if (!sni_register(g_conn)) {
        fprintf(stderr, "[caffeine] Error: cannot register with StatusNotifierWatcher\n");
        fprintf(stderr, "Is the watcher running?\n");
        goto out;
    }


    printf("\n--- Ready ---\n");
    printf("Listen for the '%s' signal on interface '%s'.\n",
           APP_SIGNAL, APP_IFACE);
    printf("Click the tray icon to activate Caffeine.\n");
    printf("Double right-click or press Ctrl+C to exit.\n");
    fflush(stdout);

    /* ── Main loop ── */
    while (g_running) {
        /* Process D-Bus messages (block up to 200ms) */
        if (!dbus_connection_read_write_dispatch(g_conn, 200)) {
            fprintf(stderr, "[caffeine] Error: D-Bus connection disconnected\n");
            break;
        }
    }

    printf("\nShutting down...\n");
    fflush(stdout);
    screensaver_uninhibit();
    ret = 0;

out:
    if (g_conn) {
        dbus_connection_unregister_object_path(g_conn, SNI_PATH);
        dbus_connection_unref(g_conn);
    }
    return ret;
}
