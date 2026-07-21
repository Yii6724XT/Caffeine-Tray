/*
 * icon.h — Embedded 22x22 ARGB-BE icon data and pixmap encoder
 */

#ifndef CAFFEINE_ICON_H
#define CAFFEINE_ICON_H

#include <dbus/dbus.h>
#include "common.h"

/* Extern reference to the embedded icon data.
 * Dimensions: [caffeine_off/on][light/dark][pixels*4] */
extern const unsigned char g_icon_data[2][2][ICON_W * ICON_H * 4];

/* Encode the current icon into an SNI a(iiay) array appended to iter. */
dbus_bool_t icon_append_pixmap(DBusMessageIter *iter);

#endif /* CAFFEINE_ICON_H */
