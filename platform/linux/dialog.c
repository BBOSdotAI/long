// Non-blocking GTK3 file & message dialogs (ABI v0.2). Never calls gtk_dialog_run (D1-D4).
// OPEN_FILES uses NUL-separated UTF-8 paths (RTv2#4); GtkFileChooserNative uses native_dialog_destroy (RTv2#9).
#include "internal.h"

typedef struct {
    uint64_t id, parent_window;
    int is_native, multi;
    void *object;
    gulong response_sig, destroy_sig;
} PendingDialog;

static GHashTable *dialogs;
static uint64_t next_dialog = 1;

static void close_dialog(PendingDialog *d, int emit_cancel) {
    if (dialogs) g_hash_table_steal(dialogs, GSIZE_TO_POINTER(d->id));
    if (d->response_sig) g_signal_handler_disconnect(d->object, d->response_sig);
    if (d->destroy_sig) g_signal_handler_disconnect(d->object, d->destroy_sig);
    if (d->is_native) {
        gtk_native_dialog_hide(GTK_NATIVE_DIALOG(d->object));
        gtk_native_dialog_destroy(GTK_NATIVE_DIALOG(d->object));
        g_object_unref(d->object);
    } else {
        gtk_widget_destroy(GTK_WIDGET(d->object));
    }
    if (emit_cancel)
        lng__queue_event(&(LngEvent){.kind = LNG_EV_DIALOG_RESULT, .handle = d->parent_window, .id = d->id, .action = 0});
    g_free(d);
}

static void on_file_response(GtkNativeDialog *native, gint response, gpointer data) {
    PendingDialog *d = data;
    if (!dialogs || g_hash_table_lookup(dialogs, GSIZE_TO_POINTER(d->id)) != d) return;
    GByteArray *out = g_byte_array_new();
    uint32_t accepted = (response == GTK_RESPONSE_ACCEPT) ? 1u : 0u;
    if (accepted && d->multi) {
        GSList *list = gtk_file_chooser_get_filenames(GTK_FILE_CHOOSER(native));
        for (GSList *it = list; it; it = it->next) {
            const char *p = it->data;
            if (!p || !g_utf8_validate(p, -1, NULL)) continue;
            if (out->len > 0) { uint8_t nul = 0; g_byte_array_append(out, &nul, 1); }
            g_byte_array_append(out, (const guint8 *)p, (guint)strlen(p));
        }
        g_slist_free_full(list, g_free);
    } else if (accepted) {
        char *p = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(native));
        if (p && g_utf8_validate(p, -1, NULL)) g_byte_array_append(out, (const guint8 *)p, (guint)strlen(p));
        g_free(p);
    }
    lng__queue_event(&(LngEvent){.kind = LNG_EV_DIALOG_RESULT, .handle = d->parent_window, .id = d->id,
                                 .action = accepted, .data = out->data, .data_len = out->len});
    g_byte_array_unref(out);
    close_dialog(d, 0);
}

static void on_msg_response(GtkDialog *dialog, gint response, gpointer data) {
    (void)dialog;
    PendingDialog *d = data;
    if (!dialogs || g_hash_table_lookup(dialogs, GSIZE_TO_POINTER(d->id)) != d) return;
    uint32_t accepted = (response == GTK_RESPONSE_OK || response == GTK_RESPONSE_YES) ? 1u : 0u;
    lng__queue_event(&(LngEvent){.kind = LNG_EV_DIALOG_RESULT, .handle = d->parent_window, .id = d->id, .action = accepted});
    close_dialog(d, 0);
}

static void on_msg_destroy(GtkWidget *widget, gpointer data) {
    (void)widget;
    PendingDialog *d = data;
    if (!dialogs || g_hash_table_lookup(dialogs, GSIZE_TO_POINTER(d->id)) != d) return;
    g_hash_table_steal(dialogs, GSIZE_TO_POINTER(d->id));
    if (d->response_sig) g_signal_handler_disconnect(d->object, d->response_sig);
    lng__queue_event(&(LngEvent){.kind = LNG_EV_DIALOG_RESULT, .handle = d->parent_window, .id = d->id, .action = 0});
    g_free(d);
}

static GtkWindow *resolve_parent(uint64_t handle, int32_t *rc) {
    *rc = LNG_OK;
    if (handle == 0) return NULL;
    LngWindow *w = lng__handle_get(handle, LNG_KIND_WINDOW);
    if (!w) { *rc = lng__fail(LNG_E_GONE, "parent window %llu does not exist", (unsigned long long)handle); return NULL; }
    return GTK_WINDOW(w->widget);
}

int32_t lng_dialog_file(uint64_t parent_window, const LngFileDialogOptions *o, uint64_t *out_id) {
    int32_t rc = lng__check(LNG_IN_LIVE);
    if (rc) return rc;
    if (!o || !out_id || o->reserved) return lng__fail(LNG_E_INVALID, "invalid file dialog options");
    if (o->kind < LNG_DIALOG_OPEN_FILE || o->kind > LNG_DIALOG_SAVE_FILE) return lng__fail(LNG_E_INVALID, "unknown dialog kind");
    if (!lng__valid_text(o->title, o->title_len) || !lng__valid_text(o->default_path, o->default_path_len) ||
        !lng__valid_text(o->default_name, o->default_name_len) || !lng__valid_text(o->filter_name, o->filter_name_len) ||
        !lng__valid_text(o->filter_patterns, o->filter_patterns_len))
        return lng__fail(LNG_E_INVALID, "file dialog text is not valid UTF-8");
    GtkWindow *parent = resolve_parent(parent_window, &rc);
    if (rc) return rc;

    GtkFileChooserAction action = o->kind == LNG_DIALOG_SAVE_FILE ? GTK_FILE_CHOOSER_ACTION_SAVE
                                : o->kind == LNG_DIALOG_OPEN_FOLDER ? GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER
                                : GTK_FILE_CHOOSER_ACTION_OPEN;
    char *title = o->title_len ? g_strndup((const char *)o->title, o->title_len) : g_strdup("Select");
    GtkFileChooserNative *native = gtk_file_chooser_native_new(title, parent, action, NULL, NULL);
    g_free(title);
    if (o->kind == LNG_DIALOG_OPEN_FILES) gtk_file_chooser_set_select_multiple(GTK_FILE_CHOOSER(native), TRUE);
    if (o->default_path_len) {
        char *p = g_strndup((const char *)o->default_path, o->default_path_len);
        gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(native), p);
        g_free(p);
    }
    if (o->default_name_len && o->kind == LNG_DIALOG_SAVE_FILE) {
        char *n = g_strndup((const char *)o->default_name, o->default_name_len);
        gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(native), n);
        g_free(n);
    }
    if (o->filter_patterns_len) {
        GtkFileFilter *filter = gtk_file_filter_new();
        if (o->filter_name_len) {
            char *fn = g_strndup((const char *)o->filter_name, o->filter_name_len);
            gtk_file_filter_set_name(filter, fn);
            g_free(fn);
        }
        char *pats = g_strndup((const char *)o->filter_patterns, o->filter_patterns_len);
        char **parts = g_strsplit(pats, ";", -1);
        for (int i = 0; parts[i]; i++) if (*parts[i]) gtk_file_filter_add_pattern(filter, parts[i]);
        g_strfreev(parts);
        g_free(pats);
        gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(native), filter);
    }
    if (!dialogs) dialogs = g_hash_table_new(g_direct_hash, g_direct_equal);
    PendingDialog *d = g_new0(PendingDialog, 1);
    *d = (PendingDialog){next_dialog++, parent_window, 1, o->kind == LNG_DIALOG_OPEN_FILES, native, 0, 0};
    d->response_sig = g_signal_connect(native, "response", G_CALLBACK(on_file_response), d);
    g_hash_table_insert(dialogs, GSIZE_TO_POINTER(d->id), d);
    *out_id = d->id;
    gtk_native_dialog_show(GTK_NATIVE_DIALOG(native));
    return LNG_OK;
}

int32_t lng_dialog_message(uint64_t parent_window, const LngMessageDialogOptions *o, uint64_t *out_id) {
    int32_t rc = lng__check(LNG_IN_LIVE);
    if (rc) return rc;
    if (!o || !out_id) return lng__fail(LNG_E_INVALID, "invalid message dialog options");
    if (o->kind < LNG_MSG_INFO || o->kind > LNG_MSG_CONFIRM || o->buttons < LNG_BTN_OK || o->buttons > LNG_BTN_YES_NO)
        return lng__fail(LNG_E_INVALID, "unknown message dialog kind or buttons");
    if (!lng__valid_text(o->title, o->title_len) || !lng__valid_text(o->message, o->message_len))
        return lng__fail(LNG_E_INVALID, "message dialog text is not valid UTF-8");
    GtkWindow *parent = resolve_parent(parent_window, &rc);
    if (rc) return rc;

    GtkMessageType mtype = o->kind == LNG_MSG_WARNING ? GTK_MESSAGE_WARNING : o->kind == LNG_MSG_ERROR ? GTK_MESSAGE_ERROR
                         : o->kind == LNG_MSG_CONFIRM ? GTK_MESSAGE_QUESTION : GTK_MESSAGE_INFO;
    GtkButtonsType btype = o->buttons == LNG_BTN_OK_CANCEL ? GTK_BUTTONS_OK_CANCEL
                         : o->buttons == LNG_BTN_YES_NO ? GTK_BUTTONS_YES_NO : GTK_BUTTONS_OK;
    char *msg = lng__dup_text(o->message, o->message_len);
    GtkWidget *dialog = gtk_message_dialog_new(parent, parent ? GTK_DIALOG_DESTROY_WITH_PARENT : 0, mtype, btype, "%s", msg);
    g_free(msg);
    if (o->title_len) {
        char *title = g_strndup((const char *)o->title, o->title_len);
        gtk_window_set_title(GTK_WINDOW(dialog), title);
        g_free(title);
    }
    if (!dialogs) dialogs = g_hash_table_new(g_direct_hash, g_direct_equal);
    PendingDialog *d = g_new0(PendingDialog, 1);
    *d = (PendingDialog){next_dialog++, parent_window, 0, 0, dialog, 0, 0};
    d->response_sig = g_signal_connect(dialog, "response", G_CALLBACK(on_msg_response), d);
    d->destroy_sig = g_signal_connect(dialog, "destroy", G_CALLBACK(on_msg_destroy), d);
    g_hash_table_insert(dialogs, GSIZE_TO_POINTER(d->id), d);
    *out_id = d->id;
    gtk_widget_show(dialog);
    return LNG_OK;
}

void lng__dialogs_cancel_for_window(uint64_t window) {
    if (!dialogs || window == 0) return;
    int emit = (lng__state() != LNG_ST_STOPPED);
    GList *keys = g_hash_table_get_keys(dialogs);
    for (GList *k = keys; k; k = k->next) {
        PendingDialog *d = g_hash_table_lookup(dialogs, k->data);
        if (d && d->parent_window == window) close_dialog(d, emit);
    }
    g_list_free(keys);
}

void lng__dialogs_cancel_all(void) {
    if (!dialogs) return;
    GList *keys = g_hash_table_get_keys(dialogs);
    for (GList *k = keys; k; k = k->next) {
        PendingDialog *d = g_hash_table_lookup(dialogs, k->data);
        if (d) close_dialog(d, 0);
    }
    g_list_free(keys);
    g_hash_table_destroy(dialogs);
    dialogs = NULL;
}
