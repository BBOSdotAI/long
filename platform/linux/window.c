// Windows. The window manager's close button never closes a window by itself (rule D6): it
// becomes WINDOW_CLOSE_REQUESTED, and Rattle decides by calling lng_window_destroy.
#include "internal.h"

static gboolean on_delete(GtkWidget *widget, GdkEvent *event, gpointer data) {
    (void)widget, (void)event;
    LngWindow *window = data;
    lng__queue_event(&(LngEvent){.kind = LNG_EV_WINDOW_CLOSE_REQUESTED, .handle = window->handle});
    return TRUE;
}

static gboolean on_configure(GtkWidget *widget, GdkEventConfigure *event, gpointer data) {
    (void)widget;
    LngWindow *window = data;
    if (event->width != window->width || event->height != window->height) {
        window->width = event->width;
        window->height = event->height;
        lng__queue_event(&(LngEvent){.kind = LNG_EV_WINDOW_RESIZED, .handle = window->handle,
                                     .width = (uint32_t)event->width, .height = (uint32_t)event->height});
    }
    return FALSE;
}

static void on_destroy(GtkWidget *widget, gpointer data) {
    (void)widget;
    LngWindow *window = data;
    lng__dialogs_cancel_for_window(window->handle);
    g_clear_object(&window->accel_group);
    lng__handle_remove(window->handle);
    lng__queue_event(&(LngEvent){.kind = LNG_EV_WINDOW_DESTROYED, .handle = window->handle});
    g_free(window);
}

int32_t lng_window_create(const LngWindowOptions *options, uint64_t *out_window) {
    int32_t rc = lng__check(LNG_IN_LIVE);
    if (rc) return rc;
    if (!options || !out_window) return lng__fail(LNG_E_INVALID, "options and out_window must not be NULL");
    if (!lng__valid_text(options->title, options->title_len)) return lng__fail(LNG_E_INVALID, "title is not UTF-8 text");
    if (options->flags & ~(LNG_WINDOW_RESIZABLE | LNG_WINDOW_VISIBLE) || options->reserved)
        return lng__fail(LNG_E_INVALID, "unknown window flags");
    if (options->width > 32767 || options->height > 32767)
        return lng__fail(LNG_E_INVALID, "size %ux%u out of range", options->width, options->height);

    LngWindow *window = g_new0(LngWindow, 1);
    window->handle = lng__handle_add(LNG_KIND_WINDOW, window);
    if (!window->handle) {
        g_free(window);
        return lng__fail(LNG_E_PLATFORM, "out of memory");
    }
    window->widget = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    window->vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(window->widget), window->vbox);
    gtk_widget_show(window->vbox); /* RTv2#15: always shown even when window starts hidden */
    char *title = g_strndup((const char *)options->title, options->title_len);
    gtk_window_set_title(GTK_WINDOW(window->widget), title);
    g_free(title);
    gtk_window_set_default_size(GTK_WINDOW(window->widget), options->width ? (int)options->width : 800,
                                options->height ? (int)options->height : 600);
    gtk_window_set_resizable(GTK_WINDOW(window->widget), (options->flags & LNG_WINDOW_RESIZABLE) != 0);
    g_signal_connect(window->widget, "delete-event", G_CALLBACK(on_delete), window);
    g_signal_connect(window->widget, "configure-event", G_CALLBACK(on_configure), window);
    g_signal_connect(window->widget, "destroy", G_CALLBACK(on_destroy), window);
    if (options->flags & LNG_WINDOW_VISIBLE) gtk_widget_show_all(window->widget);
    *out_window = window->handle;
    return LNG_OK;
}

static LngWindow *live_window(uint64_t handle, int32_t *rc) {
    if ((*rc = lng__check(LNG_IN_LIVE))) return NULL;
    LngWindow *window = lng__handle_get(handle, LNG_KIND_WINDOW);
    if (!window) *rc = lng__fail(LNG_E_GONE, "window %llu does not exist", (unsigned long long)handle);
    return window;
}

int32_t lng_window_set_title(uint64_t handle, const uint8_t *title, size_t title_len) {
    int32_t rc;
    LngWindow *window = live_window(handle, &rc);
    if (!window) return rc;
    if (!lng__valid_text(title, title_len)) return lng__fail(LNG_E_INVALID, "title is not UTF-8 text");
    char *text = g_strndup((const char *)title, title_len);
    gtk_window_set_title(GTK_WINDOW(window->widget), text);
    g_free(text);
    return LNG_OK;
}

int32_t lng_window_set_size(uint64_t handle, uint32_t width, uint32_t height) {
    int32_t rc;
    LngWindow *window = live_window(handle, &rc);
    if (!window) return rc;
    if (width == 0 || height == 0 || width > 32767 || height > 32767)
        return lng__fail(LNG_E_INVALID, "size %ux%u out of range", width, height);
    gtk_window_resize(GTK_WINDOW(window->widget), (int)width, (int)height);
    return LNG_OK;
}

int32_t lng_window_set_visible(uint64_t handle, uint32_t visible) {
    int32_t rc;
    LngWindow *window = live_window(handle, &rc);
    if (!window) return rc;
    if (visible > 1) return lng__fail(LNG_E_INVALID, "visible must be 0 or 1");
    if (visible) gtk_widget_show_all(window->widget);
    else gtk_widget_hide(window->widget);
    return LNG_OK;
}

int32_t lng_window_destroy(uint64_t handle) {
    int32_t rc;
    LngWindow *window = live_window(handle, &rc);
    if (!window) return rc;
    gtk_widget_destroy(window->widget); /* on_destroy queues the event and frees the window */
    return LNG_OK;
}

static void destroy_one(uint64_t handle, void *object) {
    (void)handle;
    gtk_widget_destroy(((LngWindow *)object)->widget);
}

void lng__windows_destroy_all(void) { lng__handle_each(LNG_KIND_WINDOW, destroy_one); }
