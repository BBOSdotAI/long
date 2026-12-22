// WebViews: creation with the top-frame bridge, navigation decisions (async, decided by Rattle),
// the navigation generation, and native -> JS messages.
#include "bridge-script.h"
#include "internal.h"

typedef struct {
    WebKitPolicyDecision *decision;
    uint64_t webview;
} Decision;

static GHashTable *decisions; /* id -> Decision*; ids fit a pointer on the 64-bit targets we build */
static uint64_t next_decision = 1;

LngWebview *lng__webview_of_view(WebKitWebView *view) { return g_object_get_data(G_OBJECT(view), "lng-webview"); }

WebKitWebView *lng__test_view(uint64_t handle) {
    LngWebview *webview = lng__handle_get(handle, LNG_KIND_WEBVIEW);
    return webview ? webview->view : NULL;
}

static uint32_t action_kind(WebKitPolicyDecisionType type, WebKitNavigationAction *action) {
    if (type == WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) return LNG_NAV_NEW_WINDOW;
    if (webkit_navigation_action_is_redirect(action)) return LNG_NAV_REDIRECT;
    return webkit_navigation_action_get_navigation_type(action) == WEBKIT_NAVIGATION_TYPE_LINK_CLICKED ? LNG_NAV_LINK
                                                                                                      : LNG_NAV_OTHER;
}

static gboolean on_decide_policy(WebKitWebView *view, WebKitPolicyDecision *decision, WebKitPolicyDecisionType type,
                                 gpointer data) {
    (void)view;
    LngWebview *webview = data;
    if (type == WEBKIT_POLICY_DECISION_TYPE_RESPONSE) return FALSE; /* WebKit's default */
    WebKitNavigationAction *action =
        webkit_navigation_policy_decision_get_navigation_action(WEBKIT_NAVIGATION_POLICY_DECISION(decision));
    const char *uri = webkit_uri_request_get_uri(webkit_navigation_action_get_request(action));
    uint64_t id = next_decision++;
    Decision *pending = g_new(Decision, 1);
    *pending = (Decision){g_object_ref(decision), webview->handle};
    g_hash_table_insert(decisions, GSIZE_TO_POINTER(id), pending);
    lng__queue_event(&(LngEvent){.kind = LNG_EV_NAVIGATION_REQUEST, .handle = webview->handle, .id = id,
                                 .generation = webview->generation, .action = action_kind(type, action),
                                 .uri = (const uint8_t *)uri, .uri_len = uri ? strlen(uri) : 0});
    return TRUE;
}

static void on_load_changed(WebKitWebView *view, WebKitLoadEvent event, gpointer data) {
    (void)view;
    LngWebview *webview = data;
    if (event == WEBKIT_LOAD_COMMITTED) {
        webview->generation++;
        lng__queue_event(&(LngEvent){.kind = LNG_EV_WEBVIEW_COMMITTED, .handle = webview->handle,
                                     .generation = webview->generation});
    }
}

/* v0 never opens a second WebView; an allowed NEW_WINDOW decision opens nothing. */
static GtkWidget *on_create(WebKitWebView *view, WebKitNavigationAction *action, gpointer data) {
    (void)view, (void)action, (void)data;
    return NULL;
}

static void finish_decision(Decision *pending, gboolean allow) {
    if (allow) webkit_policy_decision_use(pending->decision);
    else webkit_policy_decision_ignore(pending->decision);
    g_object_unref(pending->decision);
    g_free(pending);
}

void lng__decisions_cancel(uint64_t webview) {
    if (!decisions) return;
    GHashTableIter iter;
    gpointer key, value;
    g_hash_table_iter_init(&iter, decisions);
    while (g_hash_table_iter_next(&iter, &key, &value)) {
        Decision *pending = value;
        if (webview && pending->webview != webview) continue;
        g_hash_table_iter_steal(&iter);
        finish_decision(pending, FALSE);
    }
}

static void on_destroy(GtkWidget *widget, gpointer data) {
    LngWebview *webview = data;
    lng__requests_cancel(webview->handle); /* before WEBVIEW_DESTROYED, per ownership.md */
    lng__decisions_cancel(webview->handle);
    LngWindow *window = lng__handle_get(webview->window, LNG_KIND_WINDOW);
    if (window) window->webview = 0;
    lng__handle_remove(webview->handle);
    g_object_set_data(G_OBJECT(widget), "lng-webview", NULL);
    lng__queue_event(&(LngEvent){.kind = LNG_EV_WEBVIEW_DESTROYED, .handle = webview->handle});
    g_free(webview);
}

int32_t lng_webview_create(uint64_t window_handle, const LngWebviewOptions *options, uint64_t *out_webview) {
    int32_t rc = lng__check(LNG_IN_LIVE);
    if (rc) return rc;
    if (!options || !out_webview) return lng__fail(LNG_E_INVALID, "options and out_webview must not be NULL");
    LngWindow *window = lng__handle_get(window_handle, LNG_KIND_WINDOW);
    if (!window) return lng__fail(LNG_E_GONE, "window %llu does not exist", (unsigned long long)window_handle);
    if (window->webview) return lng__fail(LNG_E_STATE, "window already has a webview");
    if (!lng__valid_text(options->url, options->url_len)) return lng__fail(LNG_E_INVALID, "url is not UTF-8 text");
    if (options->flags & ~LNG_WEBVIEW_DEVTOOLS || options->reserved) return lng__fail(LNG_E_INVALID, "unknown webview flags");
    if (!decisions) decisions = g_hash_table_new(g_direct_hash, g_direct_equal);

    LngWebview *webview = g_new0(LngWebview, 1);
    webview->handle = lng__handle_add(LNG_KIND_WEBVIEW, webview);
    if (!webview->handle) {
        g_free(webview);
        return lng__fail(LNG_E_PLATFORM, "out of memory");
    }
    webview->window = window_handle;
    WebKitUserContentManager *content = webkit_user_content_manager_new();
    WebKitUserScript *bridge = webkit_user_script_new(LNG_BRIDGE_JS, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                                      WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, NULL, NULL);
    webkit_user_content_manager_add_script(content, bridge);
    webkit_user_script_unref(bridge);
    webview->view = WEBKIT_WEB_VIEW(webkit_web_view_new_with_user_content_manager(content));
    g_object_unref(content);

    WebKitSettings *settings = webkit_web_view_get_settings(webview->view);
#ifdef LNG_RELEASE
    webkit_settings_set_enable_developer_extras(settings, FALSE); /* RT#10: never in release builds */
#else
    webkit_settings_set_enable_developer_extras(settings, (options->flags & LNG_WEBVIEW_DEVTOOLS) != 0);
#endif
    webkit_settings_set_javascript_can_open_windows_automatically(settings, FALSE);

    g_object_set_data(G_OBJECT(webview->view), "lng-webview", webview);
    g_signal_connect(webview->view, "decide-policy", G_CALLBACK(on_decide_policy), webview);
    g_signal_connect(webview->view, "load-changed", G_CALLBACK(on_load_changed), webview);
    g_signal_connect(webview->view, "create", G_CALLBACK(on_create), webview);
    g_signal_connect(webview->view, "destroy", G_CALLBACK(on_destroy), webview);
    gtk_box_pack_start(GTK_BOX(window->vbox), GTK_WIDGET(webview->view), TRUE, TRUE, 0);
    gtk_widget_show(GTK_WIDGET(webview->view));
    window->webview = webview->handle;
    *out_webview = webview->handle;
    return options->url_len ? lng_webview_navigate(webview->handle, options->url, options->url_len) : LNG_OK;
}

static LngWebview *live_webview(uint64_t handle, int32_t *rc) {
    if ((*rc = lng__check(LNG_IN_LIVE))) return NULL;
    LngWebview *webview = lng__handle_get(handle, LNG_KIND_WEBVIEW);
    if (!webview) *rc = lng__fail(LNG_E_GONE, "webview %llu does not exist", (unsigned long long)handle);
    return webview;
}

int32_t lng_webview_navigate(uint64_t handle, const uint8_t *url, size_t url_len) {
    int32_t rc;
    LngWebview *webview = live_webview(handle, &rc);
    if (!webview) return rc;
    if (url_len == 0 || !lng__valid_text(url, url_len)) return lng__fail(LNG_E_INVALID, "url is empty or not UTF-8");
    char *text = g_strndup((const char *)url, url_len);
    webkit_web_view_load_uri(webview->view, text);
    g_free(text);
    return LNG_OK;
}

static void on_message_done(GObject *view, GAsyncResult *result, gpointer data) {
    (void)data;
    GError *error = NULL;
    JSCValue *value = webkit_web_view_call_async_javascript_function_finish(WEBKIT_WEB_VIEW(view), result, &error);
    if (value) g_object_unref(value);
    g_clear_error(&error); /* a page without the bridge, or mid-navigation: the message is dropped */
}

int32_t lng_webview_post_message(uint64_t handle, uint64_t generation, const uint8_t *message, size_t message_len) {
    int32_t rc;
    LngWebview *webview = live_webview(handle, &rc);
    if (!webview) return rc;
    if (generation == 0 || generation != webview->generation) return lng__fail(LNG_E_GONE, "stale navigation generation");
    if (!lng__valid_text(message, message_len)) return lng__fail(LNG_E_INVALID, "message is not UTF-8 text");
    GVariantDict args;
    g_variant_dict_init(&args, NULL);
    g_variant_dict_insert_value(&args, "message", g_variant_new_take_string(g_strndup((const char *)message, message_len)));
    /* The payload is an argument, never spliced into script text (RT#5). WebKit does not sink the
     * floating dict (LSan showed the leak), so hold our own reference across the call. */
    GVariant *arguments = g_variant_ref_sink(g_variant_dict_end(&args));
    webkit_web_view_call_async_javascript_function(webview->view, "window.__long_receive && window.__long_receive(message)",
                                                   -1, arguments, NULL, NULL, NULL, on_message_done, NULL);
    g_variant_unref(arguments);
    return LNG_OK;
}

int32_t lng_navigation_decide(uint64_t decision, uint32_t allow) {
    int32_t rc = lng__check(LNG_IN_LIVE);
    if (rc) return rc;
    if (allow > 1) return lng__fail(LNG_E_INVALID, "allow must be 0 or 1");
    Decision *pending = decisions ? g_hash_table_lookup(decisions, GSIZE_TO_POINTER(decision)) : NULL;
    if (!pending) return lng__fail(LNG_E_GONE, "decision %llu is not pending", (unsigned long long)decision);
    g_hash_table_remove(decisions, GSIZE_TO_POINTER(decision));
    finish_decision(pending, allow);
    return LNG_OK;
}
