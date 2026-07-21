/*
 * icon.c — Embedded 22x22 ARGB-BE icon data and SNI pixmap encoder
 */

#include "icon.h"

/* ──────────────────────────────────────────────
 * Embedded 22x22 icon in ARGB big-endian format
 *
 * Each pixel is 4 bytes A,R,G,B (big-endian).
 * Index: [caffeine_off/on][light/dark][pixel * 4]
 * ────────────────────────────────────────────── */
const unsigned char g_icon_data[2][2][ICON_W * ICON_H * 4] = {
    {
        /* caffeine OFF */
        {
            /* light theme */
#include "icon-cup-light.inc"
        },
        {
            /* dark theme */
#include "icon-cup-dark.inc"
        },
    },
    {
        /* caffeine ON */
        {
            /* light theme */
#include "icon-coffee-light.inc"
        },
        {
            /* dark theme */
#include "icon-coffee-dark.inc"
        },
    },
};

/* ──────────────────────────────────────────────
 * Encode the current icon into the a(iiay) array
 * format the SNI spec demands.
 * ────────────────────────────────────────────── */
dbus_bool_t icon_append_pixmap(DBusMessageIter *iter) {
    const int w = ICON_W, h = ICON_H;
    const int total_bytes = w * h * 4;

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

    int i;
    for (i = 0; i < total_bytes; i++) {
        unsigned char b = g_icon_data[g_caffeine_on][g_dark_theme][i];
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
