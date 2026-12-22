// Linux D-Bus StatusNotifierItem system tray (ABI v0.2, RTv2#11).
// Owns org.kde.StatusNotifierItem-<pid>-<seq> (released on lng_tray_clear) and requires a live watcher.
#include "internal.h"

#include <unistd.h>

static struct {
    GDBusConnection *bus;
    guint sni_reg, menu_reg;
    char *bus_name, *title, *tooltip;
    GBytes *icon_argb;
    int icon_w, icon_h;
} tray;
static unsigned tray_seq;

static const char SNI_XML[] =
    "<node><interface name='org.kde.StatusNotifierItem'>"
    "<property name='Category' type='s' access='read'/>"
    "<property name='Id' type='s' access='read'/>"
    "<property name='Title' type='s' access='read'/>"
    "<property name='Status' type='s' access='read'/>"
    "<property name='Menu' type='o' access='read'/>"
    "<property name='ItemIsMenu' type='b' access='read'/>"
    "<property name='IconPixmap' type='a(iiay)' access='read'/>"
    "<property name='ToolTip' type='(sa(iiay)ss)' access='read'/>"
    "<method name='Activate'><arg name='x' type='i' direction='in'/><arg name='y' type='i' direction='in'/></method>"
    "<method name='SecondaryActivate'><arg name='x' type='i' direction='in'/><arg name='y' type='i' direction='in'/></method>"
    "<method name='ContextMenu'><arg name='x' type='i' direction='in'/><arg name='y' type='i' direction='in'/></method>"
    "</interface></node>";

static int decode_png_argb32(const uint8_t *png, size_t len, GBytes **out_bytes, int *out_w, int *out_h) {
    *out_bytes = NULL;
    *out_w = *out_h = 0;
    if (len == 0) return 1;
    GdkPixbufLoader *loader = gdk_pixbuf_loader_new_with_type("png", NULL);
    if (!loader) return 0;
    GError *err = NULL;
    gboolean ok = gdk_pixbuf_loader_write(loader, png, len, &err) && gdk_pixbuf_loader_close(loader, &err);
    g_clear_error(&err);
    GdkPixbuf *raw = ok ? gdk_pixbuf_loader_get_pixbuf(loader) : NULL;
    if (raw) g_object_ref(raw);
    g_object_unref(loader);
    if (!raw) return 0;
    GdkPixbuf *rgba = gdk_pixbuf_get_has_alpha(raw) ? g_object_ref(raw) : gdk_pixbuf_add_alpha(raw, FALSE, 0, 0, 0);
    g_object_unref(raw);
    int w = gdk_pixbuf_get_width(rgba), h = gdk_pixbuf_get_height(rgba), stride = gdk_pixbuf_get_rowstride(rgba);
    const guchar *src = gdk_pixbuf_get_pixels(rgba);
    size_t total = (size_t)w * (size_t)h * 4u;
    uint8_t *dst = g_malloc(total);
    for (int y = 0; y < h; y++) {
        const guchar *row = src + (size_t)y * (size_t)stride;
        uint8_t *out = dst + (size_t)y * (size_t)w * 4u;
        for (int x = 0; x < w; x++) {
            out[4 * x + 0] = row[4 * x + 3];
            out[4 * x + 1] = row[4 * x + 0];
            out[4 * x + 2] = row[4 * x + 1];
            out[4 * x + 3] = row[4 * x + 2];
        }
    }
    g_object_unref(rgba);
    *out_bytes = g_bytes_new_take(dst, total);
    *out_w = w;
    *out_h = h;
    return 1;
}

static GVariant *pixmap_variant(void) {
    GVariantBuilder b;
    g_variant_builder_init(&b, G_VARIANT_TYPE("a(iiay)"));
    if (tray.icon_argb && tray.icon_w > 0 && tray.icon_h > 0) {
        gsize sz = 0;
        const uint8_t *ptr = g_bytes_get_data(tray.icon_argb, &sz);
        g_variant_builder_add(&b, "(ii@ay)", tray.icon_w, tray.icon_h, g_variant_new_fixed_array(G_VARIANT_TYPE_BYTE, ptr, sz, 1));
    }
    return g_variant_builder_end(&b);
}

static void on_sni_method(GDBusConnection *bus, const char *sender, const char *path, const char *iface, const char *method,
                          GVariant *params, GDBusMethodInvocation *inv, gpointer data) {
    (void)bus, (void)sender, (void)path, (void)iface, (void)params, (void)data;
    if (strcmp(method, "Activate") == 0) lng__queue_event(&(LngEvent){.kind = LNG_EV_TRAY_ACTIVATE});
    g_dbus_method_invocation_return_value(inv, NULL);
}

static GVariant *on_sni_prop(GDBusConnection *bus, const char *sender, const char *path, const char *iface, const char *prop,
                             GError **err, gpointer data) {
    (void)bus, (void)sender, (void)path, (void)iface, (void)err, (void)data;
    if (strcmp(prop, "Category") == 0) return g_variant_new_string("ApplicationStatus");
    if (strcmp(prop, "Id") == 0) return g_variant_new_string(tray.bus_name ? tray.bus_name : "long");
    if (strcmp(prop, "Title") == 0) return g_variant_new_string(tray.title ? tray.title : "");
    if (strcmp(prop, "Status") == 0) return g_variant_new_string("Active");
    if (strcmp(prop, "Menu") == 0) return g_variant_new_object_path("/MenuBar");
    if (strcmp(prop, "ItemIsMenu") == 0) return g_variant_new_boolean(FALSE);
    if (strcmp(prop, "IconPixmap") == 0) return pixmap_variant();
    if (strcmp(prop, "ToolTip") == 0) {
        GVariantBuilder empty;
        g_variant_builder_init(&empty, G_VARIANT_TYPE("a(iiay)"));
        return g_variant_new("(sa(iiay)ss)", "", &empty, tray.title ? tray.title : "", tray.tooltip ? tray.tooltip : "");
    }
    return NULL;
}

static int watcher_present(GDBusConnection *bus) {
    GVariant *res = g_dbus_connection_call_sync(
        bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "NameHasOwner",
        g_variant_new("(s)", "org.kde.StatusNotifierWatcher"), G_VARIANT_TYPE("(b)"), G_DBUS_CALL_FLAGS_NONE, 1000, NULL, NULL);
    if (!res) return 0;
    gboolean has = FALSE;
    g_variant_get(res, "(b)", &has);
    g_variant_unref(res);
    return has ? 1 : 0;
}

void lng__tray_shutdown(void) {
    if (tray.bus) {
        if (tray.sni_reg) g_dbus_connection_unregister_object(tray.bus, tray.sni_reg);
        lng__dbusmenu_unexport(tray.bus, tray.menu_reg);
        if (tray.bus_name) {
            GVariant *r = g_dbus_connection_call_sync(
                tray.bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "ReleaseName",
                g_variant_new("(s)", tray.bus_name), NULL, G_DBUS_CALL_FLAGS_NONE, 1000, NULL, NULL);
            if (r) g_variant_unref(r);
        }
        g_object_unref(tray.bus);
    }
    g_free(tray.bus_name);
    g_free(tray.title);
    g_free(tray.tooltip);
    if (tray.icon_argb) g_bytes_unref(tray.icon_argb);
    memset(&tray, 0, sizeof tray);
}

int32_t lng_tray_clear(void) {
    int32_t rc = lng__check(LNG_IN_LIVE);
    if (rc) return rc;
    lng__tray_shutdown();
    return LNG_OK;
}

int32_t lng_tray_set(const LngTrayOptions *o, const LngMenuItem *menu, size_t menu_count) {
    int32_t rc = lng__check(LNG_IN_LIVE);
    if (rc) return rc;
    if (!o || (o->icon_png_len && !o->icon_png)) return lng__fail(LNG_E_INVALID, "invalid tray options");
    if (!lng__valid_text(o->title, o->title_len) || !lng__valid_text(o->tooltip, o->tooltip_len))
        return lng__fail(LNG_E_INVALID, "tray text is not valid UTF-8");
    if ((rc = lng__validate_menu_items(menu, menu_count))) return rc;

    GBytes *icon = NULL;
    int iw = 0, ih = 0;
    if (!decode_png_argb32(o->icon_png, o->icon_png_len, &icon, &iw, &ih))
        return lng__fail(LNG_E_INVALID, "tray icon is not a valid PNG");
    GError *err = NULL;
    GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &err);
    if (!bus || !watcher_present(bus)) {
        if (icon) g_bytes_unref(icon);
        if (bus) g_object_unref(bus);
        int32_t fail = lng__fail(LNG_E_PLATFORM, "tray unavailable: %s", err ? err->message : "no StatusNotifierWatcher");
        g_clear_error(&err);
        return fail;
    }

    lng__tray_shutdown();
    tray.bus = bus;
    tray.bus_name = g_strdup_printf("org.kde.StatusNotifierItem-%d-%u", (int)getpid(), ++tray_seq);
    tray.title = lng__dup_text(o->title, o->title_len);
    tray.tooltip = lng__dup_text(o->tooltip, o->tooltip_len);
    tray.icon_argb = icon;
    tray.icon_w = iw;
    tray.icon_h = ih;

    tray.menu_reg = lng__dbusmenu_export(bus, menu, menu_count, &err);
    GDBusNodeInfo *info = tray.menu_reg ? g_dbus_node_info_new_for_xml(SNI_XML, &err) : NULL;
    static const GDBusInterfaceVTable vtable = {on_sni_method, on_sni_prop, NULL, {0}};
    if (info) {
        tray.sni_reg = g_dbus_connection_register_object(bus, "/StatusNotifierItem", info->interfaces[0], &vtable, NULL, NULL, &err);
        g_dbus_node_info_unref(info);
    }
    GVariant *req = tray.sni_reg ? g_dbus_connection_call_sync(
        bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "RequestName",
        g_variant_new("(su)", tray.bus_name, 0u), G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 1000, NULL, &err) : NULL;
    guint32 reply_code = 0;
    if (req) { g_variant_get(req, "(u)", &reply_code); g_variant_unref(req); }
    GVariant *reg = (reply_code == 1 || reply_code == 4) ? g_dbus_connection_call_sync(
        bus, "org.kde.StatusNotifierWatcher", "/StatusNotifierWatcher", "org.kde.StatusNotifierWatcher",
        "RegisterStatusNotifierItem", g_variant_new("(s)", tray.bus_name), NULL, G_DBUS_CALL_FLAGS_NONE, 1000, NULL, &err) : NULL;
    if (!reg) {
        int32_t fail = lng__fail(LNG_E_PLATFORM, "tray registration failed: %s", err ? err->message : "unknown");
        g_clear_error(&err);
        lng__tray_shutdown();
        return fail;
    }
    g_variant_unref(reg);
    return LNG_OK;
}
