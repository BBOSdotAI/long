// Minimal mock org.freedesktop.portal.FileChooser + org.kde.StatusNotifierWatcher in C (RTv2#7).
// Owns org.freedesktop.portal.Desktop on start, prints READY, and acquires StatusNotifierWatcher
// when EnableWatcher is called (so tests exercise watcher-less LNG_E_PLATFORM before live tray).
#include <gio/gio.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>

static GMainLoop *loop;
static GPtrArray *items;
static GDBusNodeInfo *req_info;

static const char WATCHER_XML[] =
    "<node><interface name='org.kde.StatusNotifierWatcher'>"
    "<method name='RegisterStatusNotifierItem'><arg name='service' type='s' direction='in'/></method>"
    "<method name='GetItems'><arg name='items' type='as' direction='out'/></method>"
    "<property name='RegisteredStatusNotifierItems' type='as' access='read'/>"
    "<property name='IsStatusNotifierHostRegistered' type='b' access='read'/>"
    "<property name='ProtocolVersion' type='i' access='read'/>"
    "</interface></node>";

static const char PORTAL_XML[] =
    "<node><interface name='org.freedesktop.portal.FileChooser'>"
    "<method name='OpenFile'><arg type='s' name='p' direction='in'/><arg type='s' name='t' direction='in'/>"
    "<arg type='a{sv}' name='o' direction='in'/><arg type='o' name='h' direction='out'/></method>"
    "<method name='SaveFile'><arg type='s' name='p' direction='in'/><arg type='s' name='t' direction='in'/>"
    "<arg type='a{sv}' name='o' direction='in'/><arg type='o' name='h' direction='out'/></method>"
    "<method name='EnableWatcher'/>"
    "<property name='version' type='u' access='read'/>"
    "</interface></node>";

static const char REQ_XML[] =
    "<node><interface name='org.freedesktop.portal.Request'><method name='Close'/>"
    "<signal name='Response'><arg type='u' name='r'/><arg type='a{sv}' name='res'/></signal>"
    "</interface></node>";

typedef struct { GDBusConnection *bus; char *sender, *path; guint reg; gboolean multi; } PortalReply;

static void on_term(int sig) { (void)sig; if (loop) g_main_loop_quit(loop); }

static GVariant *items_variant(void) {
    GVariantBuilder b;
    g_variant_builder_init(&b, G_VARIANT_TYPE("as"));
    for (guint i = 0; i < items->len; i++) g_variant_builder_add(&b, "s", (const char *)g_ptr_array_index(items, i));
    return g_variant_builder_end(&b);
}

static void on_watcher_method(GDBusConnection *bus, const char *s, const char *p, const char *i, const char *m,
                              GVariant *params, GDBusMethodInvocation *inv, gpointer d) {
    (void)bus, (void)s, (void)p, (void)i, (void)d;
    if (strcmp(m, "RegisterStatusNotifierItem") == 0) {
        const char *service = NULL;
        g_variant_get(params, "(&s)", &service);
        if (service && *service) g_ptr_array_add(items, g_strdup(service));
        g_dbus_method_invocation_return_value(inv, NULL);
    } else if (strcmp(m, "GetItems") == 0) {
        g_dbus_method_invocation_return_value(inv, g_variant_new("(@as)", items_variant()));
    } else {
        g_dbus_method_invocation_return_dbus_error(inv, "org.freedesktop.DBus.Error.UnknownMethod", m);
    }
}

static GVariant *on_watcher_prop(GDBusConnection *b, const char *s, const char *p, const char *i, const char *prop,
                                 GError **err, gpointer d) {
    (void)b, (void)s, (void)p, (void)i, (void)err, (void)d;
    if (strcmp(prop, "RegisteredStatusNotifierItems") == 0) return items_variant();
    if (strcmp(prop, "IsStatusNotifierHostRegistered") == 0) return g_variant_new_boolean(TRUE);
    if (strcmp(prop, "ProtocolVersion") == 0) return g_variant_new_int32(0);
    return NULL;
}

static gboolean emit_portal_reply(gpointer data) {
    PortalReply *pr = data;
    GVariantBuilder res, uris;
    g_variant_builder_init(&res, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_init(&uris, G_VARIANT_TYPE("as"));
    if (pr->multi) g_variant_builder_add(&uris, "s", "file:///tmp/first.txt");
    g_variant_builder_add(&uris, "s", "file:///tmp/line1%0Aline2.txt");
    g_variant_builder_add(&res, "{sv}", "uris", g_variant_builder_end(&uris));
    g_dbus_connection_emit_signal(pr->bus, pr->sender, pr->path, "org.freedesktop.portal.Request", "Response",
                                  g_variant_new("(u@a{sv})", 0u, g_variant_builder_end(&res)), NULL);
    g_dbus_connection_unregister_object(pr->bus, pr->reg);
    g_free(pr->sender), g_free(pr->path), g_free(pr);
    return G_SOURCE_REMOVE;
}

static void on_req_method(GDBusConnection *b, const char *s, const char *p, const char *i, const char *m,
                          GVariant *pr, GDBusMethodInvocation *inv, gpointer d) {
    (void)b, (void)s, (void)p, (void)i, (void)m, (void)pr, (void)d;
    g_dbus_method_invocation_return_value(inv, NULL);
}

static void on_portal_method(GDBusConnection *bus, const char *sender, const char *p, const char *i, const char *m,
                             GVariant *params, GDBusMethodInvocation *inv, gpointer d) {
    (void)p, (void)i, (void)d;
    if (strcmp(m, "EnableWatcher") == 0) {
        GVariant *r = g_dbus_connection_call_sync(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                  "org.freedesktop.DBus", "RequestName",
                                                  g_variant_new("(su)", "org.kde.StatusNotifierWatcher", 0u),
                                                  G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 2000, NULL, NULL);
        if (r) g_variant_unref(r);
        g_dbus_method_invocation_return_value(inv, NULL);
        return;
    }
    const char *pw = NULL, *title = NULL, *token = "t";
    GVariant *opts = NULL;
    gboolean multi = FALSE;
    g_variant_get(params, "(&s&s@a{sv})", &pw, &title, &opts);
    g_variant_lookup(opts, "handle_token", "&s", &token);
    g_variant_lookup(opts, "multiple", "b", &multi);
    char *sc = g_strdup(sender + 1);
    for (char *c = sc; *c; c++) if (*c == '.') *c = '_';
    char *hpath = g_strdup_printf("/org/freedesktop/portal/desktop/request/%s/%s", sc, token);
    g_free(sc), g_variant_unref(opts);
    static const GDBusInterfaceVTable rvt = {on_req_method, NULL, NULL, {0}};
    guint reg = g_dbus_connection_register_object(bus, hpath, req_info->interfaces[0], &rvt, NULL, NULL, NULL);
    g_dbus_method_invocation_return_value(inv, g_variant_new("(o)", hpath));
    PortalReply *pr = g_new0(PortalReply, 1);
    *pr = (PortalReply){bus, g_strdup(sender), hpath, reg, multi};
    g_timeout_add(15, emit_portal_reply, pr);
}

static GVariant *on_portal_prop(GDBusConnection *b, const char *s, const char *p, const char *i, const char *prop,
                                GError **err, gpointer d) {
    (void)b, (void)s, (void)p, (void)i, (void)err, (void)d;
    return strcmp(prop, "version") == 0 ? g_variant_new_uint32(3u) : NULL;
}

static void on_name_changed(GDBusConnection *b, const char *s, const char *p, const char *i, const char *sig,
                            GVariant *params, gpointer d) {
    (void)b, (void)s, (void)p, (void)i, (void)sig, (void)d;
    const char *name = NULL, *old_o = NULL, *new_o = NULL;
    g_variant_get(params, "(&s&s&s)", &name, &old_o, &new_o);
    if (name && new_o && *new_o == '\0') {
        for (guint k = 0; k < items->len; k++) {
            if (strcmp(g_ptr_array_index(items, k), name) == 0) { g_ptr_array_remove_index(items, k); break; }
        }
    }
}

int main(void) {
    signal(SIGTERM, on_term), signal(SIGINT, on_term);
    items = g_ptr_array_new_with_free_func(g_free);
    GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, NULL);
    if (!bus) return 1;
    GDBusNodeInfo *winfo = g_dbus_node_info_new_for_xml(WATCHER_XML, NULL);
    GDBusNodeInfo *pinfo = g_dbus_node_info_new_for_xml(PORTAL_XML, NULL);
    req_info = g_dbus_node_info_new_for_xml(REQ_XML, NULL);
    static const GDBusInterfaceVTable wvt = {on_watcher_method, on_watcher_prop, NULL, {0}};
    static const GDBusInterfaceVTable pvt = {on_portal_method, on_portal_prop, NULL, {0}};
    guint wreg = g_dbus_connection_register_object(bus, "/StatusNotifierWatcher", winfo->interfaces[0], &wvt, NULL, NULL, NULL);
    guint preg = g_dbus_connection_register_object(bus, "/org/freedesktop/portal/desktop", pinfo->interfaces[0], &pvt, NULL, NULL, NULL);
    g_dbus_node_info_unref(winfo), g_dbus_node_info_unref(pinfo);
    if (!wreg || !preg) return 2;
    guint sub = g_dbus_connection_signal_subscribe(bus, "org.freedesktop.DBus", "org.freedesktop.DBus", "NameOwnerChanged",
                                                   "/org/freedesktop/DBus", NULL, G_DBUS_SIGNAL_FLAGS_NONE, on_name_changed, NULL, NULL);
    GVariant *r = g_dbus_connection_call_sync(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                                              "RequestName", g_variant_new("(su)", "org.freedesktop.portal.Desktop", 0u),
                                              G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 2000, NULL, NULL);
    if (!r) return 3;
    g_variant_unref(r);
    puts("READY");
    fflush(stdout);
    loop = g_main_loop_new(NULL, FALSE);
    g_main_loop_run(loop);
    g_main_loop_unref(loop);
    g_dbus_connection_signal_unsubscribe(bus, sub);
    g_dbus_connection_unregister_object(bus, preg);
    g_dbus_connection_unregister_object(bus, wreg);
    g_dbus_node_info_unref(req_info);
    g_object_unref(bus);
    g_ptr_array_free(items, TRUE);
    return 0;
}
