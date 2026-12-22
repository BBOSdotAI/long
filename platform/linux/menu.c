// Native GTK3 window menu bars (ABI v0.2, RTv2#15).
// Validates acyclic parent_id references, replaces GtkAccelGroup without leaks, packs menubar
// at index 0 above the WebView, sets check state before connecting activate, leaf-only activate.
#include "internal.h"

typedef struct {
    uint64_t window;
    uint32_t item_id;
} MenuClick;

static void free_click(gpointer data, GClosure *closure) {
    (void)closure;
    g_free(data);
}

static void on_item_activate(GtkMenuItem *item, gpointer data) {
    (void)item;
    MenuClick *click = data;
    lng__queue_event(&(LngEvent){.kind = LNG_EV_MENU_CLICKED, .handle = click->window, .action = click->item_id});
}

int32_t lng__validate_menu_items(const LngMenuItem *items, size_t count) {
    if (count && !items) return lng__fail(LNG_E_INVALID, "menu items pointer is NULL");
    for (size_t i = 0; i < count; i++) {
        const LngMenuItem *it = &items[i];
        if (it->id == 0) return lng__fail(LNG_E_INVALID, "menu item id must be non-zero");
        if (it->kind < LNG_MENU_ITEM || it->kind > LNG_MENU_CHECK) return lng__fail(LNG_E_INVALID, "unknown menu item kind");
        if (it->flags & ~(LNG_MENU_ENABLED | LNG_MENU_CHECKED)) return lng__fail(LNG_E_INVALID, "unknown menu item flags");
        if (!lng__valid_text(it->label, it->label_len) || !lng__valid_text(it->accel, it->accel_len))
            return lng__fail(LNG_E_INVALID, "menu item text is not valid UTF-8");
        for (size_t j = 0; j < i; j++)
            if (items[j].id == it->id) return lng__fail(LNG_E_INVALID, "duplicate menu item id %u", it->id);
        if (it->parent_id != 0) {
            int found = 0;
            for (size_t j = 0; j < i; j++) {
                if (items[j].id == it->parent_id && items[j].kind == LNG_MENU_SUBMENU) { found = 1; break; }
            }
            if (!found) return lng__fail(LNG_E_INVALID, "menu item %u parent %u must precede it as a submenu", it->id, it->parent_id);
        }
        if (it->accel_len > 0) {
            char *acc = g_strndup((const char *)it->accel, it->accel_len);
            guint key = 0;
            GdkModifierType mods = 0;
            gtk_accelerator_parse(acc, &key, &mods);
            g_free(acc);
            if (key == 0) return lng__fail(LNG_E_INVALID, "invalid menu accelerator on item %u", it->id);
        }
    }
    return LNG_OK;
}

int32_t lng_window_set_menu(uint64_t handle, const LngMenuItem *items, size_t count) {
    int32_t rc = lng__check(LNG_IN_LIVE);
    if (rc) return rc;
    LngWindow *window = lng__handle_get(handle, LNG_KIND_WINDOW);
    if (!window) return lng__fail(LNG_E_GONE, "window %llu does not exist", (unsigned long long)handle);
    if ((rc = lng__validate_menu_items(items, count))) return rc;

    if (window->menubar) {
        gtk_widget_destroy(window->menubar);
        window->menubar = NULL;
    }
    if (window->accel_group) {
        gtk_window_remove_accel_group(GTK_WINDOW(window->widget), window->accel_group);
        g_clear_object(&window->accel_group);
    }
    if (count == 0) return LNG_OK;

    GtkWidget *menubar = gtk_menu_bar_new();
    GtkAccelGroup *accel = gtk_accel_group_new();
    gtk_window_add_accel_group(GTK_WINDOW(window->widget), accel);
    GHashTable *submenus = g_hash_table_new(g_direct_hash, g_direct_equal);

    for (size_t i = 0; i < count; i++) {
        const LngMenuItem *it = &items[i];
        GtkWidget *parent = it->parent_id ? g_hash_table_lookup(submenus, GUINT_TO_POINTER(it->parent_id)) : menubar;
        char *label = lng__dup_text(it->label, it->label_len);
        GtkWidget *w = NULL;
        if (it->kind == LNG_MENU_SEPARATOR) {
            w = gtk_separator_menu_item_new();
        } else if (it->kind == LNG_MENU_CHECK) {
            w = gtk_check_menu_item_new_with_mnemonic(label);
            /* RTv2#15: set active state BEFORE connecting activate to avoid spurious clicks. */
            gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(w), (it->flags & LNG_MENU_CHECKED) != 0);
        } else {
            w = gtk_menu_item_new_with_mnemonic(label);
        }
        g_free(label);
        if (it->kind != LNG_MENU_SEPARATOR) gtk_widget_set_sensitive(w, (it->flags & LNG_MENU_ENABLED) != 0);
        if (it->kind == LNG_MENU_SUBMENU) {
            GtkWidget *sub = gtk_menu_new();
            gtk_menu_item_set_submenu(GTK_MENU_ITEM(w), sub);
            g_hash_table_insert(submenus, GUINT_TO_POINTER(it->id), sub);
        } else if (it->kind == LNG_MENU_ITEM || it->kind == LNG_MENU_CHECK) {
            MenuClick *click = g_new(MenuClick, 1);
            *click = (MenuClick){handle, it->id};
            g_signal_connect_data(w, "activate", G_CALLBACK(on_item_activate), click, free_click, 0);
            if (it->accel_len > 0) {
                char *acc = g_strndup((const char *)it->accel, it->accel_len);
                guint key = 0;
                GdkModifierType mods = 0;
                gtk_accelerator_parse(acc, &key, &mods);
                g_free(acc);
                gtk_widget_add_accelerator(w, "activate", accel, key, mods, GTK_ACCEL_VISIBLE);
            }
        }
        gtk_menu_shell_append(GTK_MENU_SHELL(parent), w);
    }
    g_hash_table_destroy(submenus);
    window->menubar = menubar;
    window->accel_group = accel;
    gtk_box_pack_start(GTK_BOX(window->vbox), menubar, FALSE, FALSE, 0);
    gtk_box_reorder_child(GTK_BOX(window->vbox), menubar, 0); /* RTv2#15: always above WebView */
    gtk_widget_show_all(menubar);
    return LNG_OK;
}
