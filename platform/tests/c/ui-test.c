// ABI v0.2 C test: portal file dialogs (newline + NUL multi-file), message confirm, parent-close
// cancel, menus (replacement, vbox index 0, leaf-only activate), and D-Bus tray lifecycle.
#include "../../linux/internal.h"
#include "check.h"

#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

static const uint8_t PNG_1X1[] = {
    0x89,0x50,0x4e,0x47,0x0d,0x0a,0x1a,0x0a,0x00,0x00,0x00,0x0d,0x49,0x48,0x44,0x52,0x00,0x00,0x00,0x01,
    0x00,0x00,0x00,0x01,0x08,0x06,0x00,0x00,0x00,0x1f,0x15,0xc4,0x89,0x00,0x00,0x00,0x0d,0x49,0x44,0x41,
    0x54,0x78,0x9c,0x63,0xf8,0xcf,0xc0,0xf0,0x1f,0x00,0x05,0x00,0x01,0xff,0x89,0x99,0x3d,0x1d,0x00,0x00,
    0x00,0x00,0x49,0x45,0x4e,0x44,0xae,0x42,0x60,0x82
};

static uint64_t win1, win2, wv1, d_save, d_multi, d_msg, d_parent;
static int got_save, got_multi, got_msg, got_parent_cancel, menu_clicks, tray_activates, tray_menu_clicks, stage, caller_started;
static pthread_t caller_th;
static GPid watcher_pid;
static char *sni_name;

static size_t watcher_item_count(GDBusConnection *bus, char **first_out) {
    GVariant *r = g_dbus_connection_call_sync(bus, "org.kde.StatusNotifierWatcher", "/StatusNotifierWatcher",
                                              "org.kde.StatusNotifierWatcher", "GetItems", NULL, G_VARIANT_TYPE("(as)"),
                                              G_DBUS_CALL_FLAGS_NONE, 2000, NULL, NULL);
    CHECK(r != NULL);
    GVariantIter *it = NULL;
    g_variant_get(r, "(as)", &it);
    size_t n = 0;
    const char *s = NULL;
    while (g_variant_iter_loop(it, "&s", &s)) {
        if (n == 0 && first_out) *first_out = g_strdup(s);
        n++;
    }
    g_variant_iter_free(it);
    g_variant_unref(r);
    return n;
}

static void *dbus_caller(void *arg) {
    char *name = arg;
    GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, NULL);
    GVariant *a = g_dbus_connection_call_sync(bus, name, "/StatusNotifierItem", "org.kde.StatusNotifierItem",
                                              "Activate", g_variant_new("(ii)", 0, 0), NULL, 0, 2000, NULL, NULL);
    CHECK(a != NULL);
    g_variant_unref(a);
    GVariant *l = g_dbus_connection_call_sync(bus, name, "/MenuBar", "com.canonical.dbusmenu", "GetLayout",
                                              g_variant_new("(iias)", 0, -1, NULL), NULL, 0, 2000, NULL, NULL);
    CHECK(l != NULL);
    g_variant_unref(l);
    GVariant *e = g_dbus_connection_call_sync(bus, name, "/MenuBar", "com.canonical.dbusmenu", "Event",
                                              g_variant_new("(isvu)", 10, "clicked", g_variant_new_string(""), 0u),
                                              NULL, 0, 2000, NULL, NULL);
    CHECK(e != NULL);
    g_variant_unref(e);
    g_object_unref(bus);
    g_free(name);
    return NULL;
}

static gboolean drive_step(gpointer unused) {
    (void)unused;
    if (stage == 0) {
        GList *tops = gtk_window_list_toplevels();
        for (GList *it = tops; it; it = it->next) {
            if (GTK_IS_MESSAGE_DIALOG(it->data)) {
                const char *t = gtk_window_get_title(GTK_WINDOW(it->data));
                if (t && strcmp(t, "Ask") == 0) g_signal_emit_by_name(it->data, "response", GTK_RESPONSE_YES);
            }
        }
        g_list_free(tops);
        CHECK(lng_window_destroy(win2) == LNG_OK); /* cancels d_parent */
        stage = 1;
        return G_SOURCE_CONTINUE;
    }
    if (stage == 1 && got_save && got_multi && got_msg && got_parent_cancel) {
        LngWindow *w = lng__handle_get(win1, LNG_KIND_WINDOW);
        GList *kids = gtk_container_get_children(GTK_CONTAINER(w->vbox));
        CHECK(kids && kids->data == w->menubar); /* RTv2#15: menubar at vbox index 0 above WebView */
        g_list_free(kids);
        GList *top = gtk_container_get_children(GTK_CONTAINER(w->menubar));
        GtkWidget *sub_item = top->data;
        gtk_menu_item_activate(GTK_MENU_ITEM(sub_item)); /* submenu must NOT queue MENU_CLICKED */
        GtkWidget *sub = gtk_menu_item_get_submenu(GTK_MENU_ITEM(sub_item));
        GList *sub_kids = gtk_container_get_children(GTK_CONTAINER(sub));
        gtk_menu_item_activate(GTK_MENU_ITEM(sub_kids->data)); /* leaf item id=2 */
        g_list_free(sub_kids), g_list_free(top);
        GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, NULL);
        CHECK(watcher_item_count(bus, &sni_name) == 1 && sni_name != NULL);
        g_object_unref(bus);
        CHECK(pthread_create(&caller_th, NULL, dbus_caller, g_strdup(sni_name)) == 0);
        caller_started = 1;
        stage = 2;
        return G_SOURCE_CONTINUE;
    }
    if (stage == 2 && menu_clicks == 1 && tray_activates == 1 && tray_menu_clicks == 1) {
        CHECK(lng_tray_clear() == LNG_OK);
        GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, NULL);
        for (int i = 0; i < 20 && watcher_item_count(bus, NULL) != 0; i++) g_usleep(20000);
        CHECK(watcher_item_count(bus, NULL) == 0); /* RTv2#11: no ghost icon */
        g_object_unref(bus);
        CHECK(lng_window_set_menu(win1, NULL, 0) == LNG_OK);
        CHECK(lng_window_destroy(win1) == LNG_OK);
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

static void on_event(const LngEvent *ev, void *user) {
    (void)user;
    if (ev->kind == LNG_EV_APP_READY) {
        const uint8_t t[] = "ui-test", url[] = "about:blank";
        CHECK(lng_window_create(&(LngWindowOptions){.title = t, .title_len = sizeof t - 1, .width = 400, .height = 300,
                                                    .flags = LNG_WINDOW_VISIBLE}, &win1) == LNG_OK);
        CHECK(lng_webview_create(win1, &(LngWebviewOptions){.url = url, .url_len = sizeof url - 1}, &wv1) == LNG_OK);
        CHECK(lng_window_create(&(LngWindowOptions){.title = t, .title_len = sizeof t - 1, .width = 200, .height = 200},
                                &win2) == LNG_OK);
        /* Watcher-less tray must return LNG_E_PLATFORM (RTv2#11); invalid PNG must return LNG_E_INVALID. */
        LngTrayOptions to = {(const uint8_t *)"Long", 4, (const uint8_t *)"Tip", 3, PNG_1X1, sizeof PNG_1X1};
        CHECK(lng_tray_set(&to, NULL, 0) == LNG_E_PLATFORM);
        LngTrayOptions bad = {(const uint8_t *)"Long", 4, (const uint8_t *)"Tip", 3, (const uint8_t *)"notpng", 6};
        CHECK(lng_tray_set(&bad, NULL, 0) == LNG_E_INVALID);
        /* Activate mock StatusNotifierWatcher synchronously via D-Bus. */
        GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, NULL);
        GVariant *en = g_dbus_connection_call_sync(bus, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                                                   "org.freedesktop.portal.FileChooser", "EnableWatcher", NULL, NULL,
                                                   G_DBUS_CALL_FLAGS_NONE, 2000, NULL, NULL);
        CHECK(en != NULL);
        g_variant_unref(en), g_object_unref(bus);
        LngMenuItem tmenu[] = {{10, 0, LNG_MENU_ITEM, LNG_MENU_ENABLED, (const uint8_t *)"Quit", 4, (const uint8_t *)"", 0}};
        CHECK(lng_tray_set(&to, tmenu, 1) == LNG_OK);
        LngMenuItem m1[] = {
            {1, 0, LNG_MENU_SUBMENU, LNG_MENU_ENABLED, (const uint8_t *)"_File", 5, (const uint8_t *)"", 0},
            {2, 1, LNG_MENU_CHECK, LNG_MENU_ENABLED | LNG_MENU_CHECKED, (const uint8_t *)"_Check", 6, (const uint8_t *)"<Control>k", 10},
        };
        CHECK(lng_window_set_menu(win1, m1, 2) == LNG_OK);
        CHECK(lng_window_set_menu(win1, m1, 2) == LNG_OK);
        LngFileDialogOptions fo = {.kind = LNG_DIALOG_SAVE_FILE, .title = (const uint8_t *)"Save", .title_len = 4,
                                   .default_name = (const uint8_t *)"line1\nline2.txt", .default_name_len = 15};
        CHECK(lng_dialog_file(win1, &fo, &d_save) == LNG_OK);
        LngFileDialogOptions fm = {.kind = LNG_DIALOG_OPEN_FILES, .title = (const uint8_t *)"Open", .title_len = 4,
                                   .filter_name = (const uint8_t *)"Text", .filter_name_len = 4,
                                   .filter_patterns = (const uint8_t *)"*.txt;*.md", .filter_patterns_len = 10};
        CHECK(lng_dialog_file(win1, &fm, &d_multi) == LNG_OK);
        LngMessageDialogOptions mo1 = {LNG_MSG_CONFIRM, LNG_BTN_YES_NO, (const uint8_t *)"Ask", 3, (const uint8_t *)"Sure?", 5};
        LngMessageDialogOptions mo2 = {LNG_MSG_CONFIRM, LNG_BTN_YES_NO, (const uint8_t *)"Ask2", 4, (const uint8_t *)"Sure?", 5};
        CHECK(lng_dialog_message(win1, &mo1, &d_msg) == LNG_OK);
        CHECK(lng_dialog_message(win2, &mo2, &d_parent) == LNG_OK);
        g_timeout_add(30, drive_step, NULL);
    } else if (ev->kind == LNG_EV_DIALOG_RESULT) {
        if (ev->id == d_save) {
            CHECK(ev->action == 1 && ev->data_len == 20 && memcmp(ev->data, "/tmp/line1\nline2.txt", 20) == 0);
            got_save = 1;
        } else if (ev->id == d_multi) {
            static const char EXP[35] = "/tmp/first.txt\0/tmp/line1\nline2.txt";
            CHECK(ev->action == 1 && ev->data_len == sizeof EXP && memcmp(ev->data, EXP, sizeof EXP) == 0);
            got_multi = 1;
        } else if (ev->id == d_msg) { CHECK(ev->action == 1); got_msg = 1; }
        else if (ev->id == d_parent) { CHECK(ev->action == 0); got_parent_cancel = 1; }
    } else if (ev->kind == LNG_EV_MENU_CLICKED) { CHECK(ev->handle == win1 && ev->action == 2); menu_clicks++; }
    else if (ev->kind == LNG_EV_TRAY_ACTIVATE) { tray_activates++; }
    else if (ev->kind == LNG_EV_TRAY_MENU_CLICKED) { CHECK(ev->action == 10); tray_menu_clicks++; }
    else if (ev->kind == LNG_EV_WINDOW_DESTROYED && ev->handle == win1) { CHECK(lng_quit() == LNG_OK); }
}

int main(void) {
    const char *watcher = getenv("TRAY_WATCHER");
    CHECK(watcher != NULL);
    char *argv[] = {(char *)watcher, NULL};
    gint out_fd = -1;
    CHECK(g_spawn_async_with_pipes(NULL, argv, NULL, G_SPAWN_DO_NOT_REAP_CHILD, NULL, NULL, &watcher_pid,
                                   NULL, &out_fd, NULL, NULL));
    char buf[16] = {0};
    CHECK(read(out_fd, buf, 5) == 5 && memcmp(buf, "READY", 5) == 0);
    close(out_fd);
    setenv("GTK_USE_PORTAL", "1", 1);
    CHECK(lng_init() == LNG_OK);
    CHECK(lng_set_event_handler(on_event, NULL) == LNG_OK);
    CHECK(lng_run() == LNG_OK);
    CHECK(lng_shutdown() == LNG_OK);
    if (caller_started) pthread_join(caller_th, NULL);
    kill(watcher_pid, SIGTERM);
    waitpid(watcher_pid, NULL, 0);
    g_spawn_close_pid(watcher_pid);
    g_free(sni_name);
    CHECK(got_save && got_multi && got_msg && got_parent_cancel && menu_clicks == 1 && tray_activates == 1 && tray_menu_clicks == 1);
    CHECK(lng__handle_live() == 0);
    puts("ui-test ok");
    return 0;
}
