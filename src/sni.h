/*
 * sni.h — StatusNotifierItem D-Bus protocol implementation
 */

#ifndef SNI_H
#define SNI_H

#include <dbus/dbus.h>

typedef enum {
    SNI_DISPATCH_HANDLED,       /* message handled internally (reply sent) */
    SNI_DISPATCH_NOT_OURS,      /* not for us, pass to next handler */
    SNI_DISPATCH_ACTIVATE,      /* Activate method: caller should toggle */
    SNI_DISPATCH_CONTEXT_MENU /* ContextMenu method: caller should handle */
} SniDispatchResult;

/* Dispatch an incoming D-Bus message for the SNI object path.
 * Replies are sent internally for introspection, properties and errors.
 * For Activate/ContextMenu an empty reply is sent and the action is
 * returned so the caller can run application-specific logic. */
SniDispatchResult sni_dispatch_message(DBusConnection *conn, DBusMessage *msg);

/* Register the SNI with the StatusNotifierWatcher. */
dbus_bool_t sni_register(DBusConnection *conn);

/* Emit SNI change signals. */
void sni_emit_new_icon(void);
void sni_emit_new_tooltip(void);

#endif /* SNI_H */
