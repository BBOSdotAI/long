// Minimal com.canonical.dbusmenu exporter for the Linux system tray (/MenuBar, RTv2#11).
#include "internal.h"

typedef struct {
    uint32_t id, parent_id, kind, flags;
    char *label;
} MenuEntry;

typedef struct {
    MenuEntry *items;
    size_t count;
    guint32 revision;
} DbusMenuState;

static const char MENU_XML[] =
    "<node><interface name='com.canonical.dbusmenu'>"
    "<method name='GetLayout'>"
    "  <arg name='parentId' type='i' direction='in'/>"
    "  <arg name='recursionDepth' type='i' direction='in'/>"
    "  <arg name='propertyNames' type='as' direction='in'/>"
    "  <arg name='revision' type='u' direction='out'/>"
    "  <arg name='layout' type='(ia{sv}av)' direction='out'/>"
    "</method>"
    "<method name='Event'>"
    "  <arg name='id' type='i' direction='in'/>"
    "  <arg name='eventId' type='s' direction='in'/>"
    "  <arg name='data' type='v' direction='in'/>"
    "  <arg name='timestamp' type='u' direction='in'/>"
    "</method>"
    "<method name='AboutToShow'>"
    "  <arg name='id' type='i' direction='in'/>"
    "  <arg name='needUpdate' type='b' direction='out'/>"
    "</method>"
    "<signal name='LayoutUpdated'><arg name='revision' type='u'/><arg name='parent' type='i'/></signal>"
    "<property name='Version' type='u' access='read'/>"
    "<property name='Status' type='s' access='read'/>"
    "</interface></node>";

static void free_state(gpointer data) {
    DbusMenuState *st = data;
    for (size_t i = 0; i < st->count; i++) g_free(st->items[i].label);
    g_free(st->items);
    g_free(st);
}

static GVariant *build_node(const DbusMenuState *st, int32_t id, int32_t depth) {
    GVariantBuilder props, children;
    g_variant_builder_init(&props, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_init(&children, G_VARIANT_TYPE("av"));
    const MenuEntry *self = NULL;
    for (size_t i = 0; i < st->count; i++)
        if ((int32_t)st->items[i].id == id) { self = &st->items[i]; break; }
    if (id == 0) {
        g_variant_builder_add(&props, "{sv}", "children-display", g_variant_new_string("submenu"));
    } else if (self) {
        if (self->kind == LNG_MENU_SEPARATOR) {
            g_variant_builder_add(&props, "{sv}", "type", g_variant_new_string("separator"));
        } else {
            g_variant_builder_add(&props, "{sv}", "label", g_variant_new_string(self->label));
            g_variant_builder_add(&props, "{sv}", "enabled", g_variant_new_boolean((self->flags & LNG_MENU_ENABLED) != 0));
            if (self->kind == LNG_MENU_SUBMENU)
                g_variant_builder_add(&props, "{sv}", "children-display", g_variant_new_string("submenu"));
            if (self->kind == LNG_MENU_CHECK) {
                g_variant_builder_add(&props, "{sv}", "toggle-type", g_variant_new_string("checkmark"));
                g_variant_builder_add(&props, "{sv}", "toggle-state", g_variant_new_int32((self->flags & LNG_MENU_CHECKED) ? 1 : 0));
            }
        }
    }
    if (depth != 0) {
        int32_t next_depth = depth > 0 ? depth - 1 : -1;
        for (size_t i = 0; i < st->count; i++) {
            if ((int32_t)st->items[i].parent_id == id)
                g_variant_builder_add(&children, "v", build_node(st, (int32_t)st->items[i].id, next_depth));
        }
    }
    return g_variant_new("(ia{sv}av)", id, &props, &children);
}

static void on_method(GDBusConnection *bus, const char *sender, const char *path, const char *iface, const char *method,
                      GVariant *params, GDBusMethodInvocation *inv, gpointer data) {
    (void)bus, (void)sender, (void)path, (void)iface;
    DbusMenuState *st = data;
    if (strcmp(method, "GetLayout") == 0) {
        gint32 parent_id = 0, depth = -1;
        GVariant *names = NULL;
        g_variant_get(params, "(ii@as)", &parent_id, &depth, &names);
        g_variant_unref(names);
        GVariant *layout = build_node(st, parent_id, depth);
        g_dbus_method_invocation_return_value(inv, g_variant_new("(u@(ia{sv}av))", st->revision, layout));
    } else if (strcmp(method, "Event") == 0) {
        gint32 id = 0;
        const char *ev = NULL;
        GVariant *val = NULL;
        guint32 ts = 0;
        g_variant_get(params, "(i&svu)", &id, &ev, &val, &ts);
        if (val) g_variant_unref(val);
        if (ev && strcmp(ev, "clicked") == 0 && id > 0) {
            for (size_t i = 0; i < st->count; i++) {
                const MenuEntry *e = &st->items[i];
                if (e->id == (uint32_t)id && (e->kind == LNG_MENU_ITEM || e->kind == LNG_MENU_CHECK) &&
                    (e->flags & LNG_MENU_ENABLED)) {
                    lng__queue_event(&(LngEvent){.kind = LNG_EV_TRAY_MENU_CLICKED, .action = e->id});
                    break;
                }
            }
        }
        g_dbus_method_invocation_return_value(inv, NULL);
    } else if (strcmp(method, "AboutToShow") == 0) {
        g_dbus_method_invocation_return_value(inv, g_variant_new("(b)", FALSE));
    } else {
        g_dbus_method_invocation_return_dbus_error(inv, "org.freedesktop.DBus.Error.UnknownMethod", method);
    }
}

static GVariant *on_prop(GDBusConnection *bus, const char *sender, const char *path, const char *iface, const char *prop,
                         GError **err, gpointer data) {
    (void)bus, (void)sender, (void)path, (void)iface, (void)err, (void)data;
    if (strcmp(prop, "Version") == 0) return g_variant_new_uint32(3);
    if (strcmp(prop, "Status") == 0) return g_variant_new_string("normal");
    return NULL;
}

guint lng__dbusmenu_export(GDBusConnection *bus, const LngMenuItem *items, size_t count, GError **error) {
    DbusMenuState *st = g_new0(DbusMenuState, 1);
    st->revision = 1;
    st->count = count;
    if (count) {
        st->items = g_new0(MenuEntry, count);
        for (size_t i = 0; i < count; i++) {
            st->items[i] = (MenuEntry){items[i].id, items[i].parent_id, items[i].kind, items[i].flags,
                                       lng__dup_text(items[i].label, items[i].label_len)};
        }
    }
    GDBusNodeInfo *info = g_dbus_node_info_new_for_xml(MENU_XML, error);
    if (!info) { free_state(st); return 0; }
    static const GDBusInterfaceVTable vtable = {on_method, on_prop, NULL, {0}};
    guint id = g_dbus_connection_register_object(bus, "/MenuBar", info->interfaces[0], &vtable, st, free_state, error);
    g_dbus_node_info_unref(info);
    if (id) g_dbus_connection_emit_signal(bus, NULL, "/MenuBar", "com.canonical.dbusmenu", "LayoutUpdated",
                                          g_variant_new("(ui)", st->revision, 0), NULL);
    return id;
}

void lng__dbusmenu_unexport(GDBusConnection *bus, guint reg_id) {
    if (bus && reg_id) g_dbus_connection_unregister_object(bus, reg_id);
}
