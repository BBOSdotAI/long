// The long:// scheme. long://ipc/ carries IPC (POST only); every other host is a SCHEME_REQUEST
// whose path policy belongs to Rattle (RT#13). Requests wait in a table until answered once.
#include "internal.h"

typedef struct {
    WebKitURISchemeRequest *request;
    uint64_t webview, generation;
    int ipc;
} Request;

static GHashTable *requests; /* id -> Request* */
static uint64_t next_request = 1;

size_t lng__pending_requests(void) { return requests ? g_hash_table_size(requests) : 0; }

static void finish(WebKitURISchemeRequest *request, guint status, const char *mime, SoupMessageHeaders *headers,
                   const uint8_t *body, size_t body_len, int ipc) {
    GBytes *bytes = g_bytes_new(body_len ? body : NULL, body_len);
    GInputStream *stream = g_memory_input_stream_new_from_bytes(bytes);
    WebKitURISchemeResponse *response = webkit_uri_scheme_response_new(stream, (gint64)body_len);
    webkit_uri_scheme_response_set_status(response, status, NULL);
    webkit_uri_scheme_response_set_content_type(response, mime);
    if (!headers) headers = soup_message_headers_new(SOUP_MESSAGE_HEADERS_RESPONSE);
    /* Rattle may name another allowed origin (a dev server); C's own refusals keep long://app. */
    if (ipc && !soup_message_headers_get_one(headers, "Access-Control-Allow-Origin"))
        soup_message_headers_replace(headers, "Access-Control-Allow-Origin", "long://app");
    webkit_uri_scheme_response_set_http_headers(response, headers); /* takes ownership */
    webkit_uri_scheme_request_finish_with_response(request, response);
    g_object_unref(response);
    g_object_unref(stream);
    g_bytes_unref(bytes);
}

static void refuse(WebKitURISchemeRequest *request, guint status, int ipc) {
    finish(request, status, "text/plain", NULL, NULL, 0, ipc);
}

/* Reads at most limit + 1 bytes, so an oversized body is detected without copying it all. */
static GByteArray *read_body(WebKitURISchemeRequest *request, uint64_t limit) {
    GByteArray *body = g_byte_array_new();
    GInputStream *stream = webkit_uri_scheme_request_get_http_body(request);
    if (!stream) return body;
    guint8 chunk[16384];
    gsize got;
    while (body->len <= limit && g_input_stream_read_all(stream, chunk, sizeof chunk, &got, NULL, NULL) && got) {
        g_byte_array_append(body, chunk, (guint)got);
    }
    g_object_unref(stream);
    return body;
}

static const char *header(WebKitURISchemeRequest *request, const char *name) {
    SoupMessageHeaders *headers = webkit_uri_scheme_request_get_http_headers(request);
    const char *value = headers ? soup_message_headers_get_one(headers, name) : NULL;
    return value ? value : "";
}

static int same_page_ignoring_fragment(const char *referer, const char *page) {
    if (!referer || !page || !*referer) return 0;
    size_t len = strcspn(page, "#");
    return len > 0 && strlen(referer) == len && memcmp(referer, page, len) == 0;
}

static void on_request(WebKitURISchemeRequest *request, gpointer unused) {
    (void)unused;
    const char *uri = webkit_uri_scheme_request_get_uri(request);
    int ipc = g_str_has_prefix(uri, "long://ipc/") || strcmp(uri, "long://ipc") == 0;
    WebKitWebView *view = webkit_uri_scheme_request_get_web_view(request);
    LngWebview *webview = view ? lng__webview_of_view(view) : NULL;
    const char *method = webkit_uri_scheme_request_get_http_method(request);
    if (!method) method = "GET";
    guint refusal = !webview || lng__state() == LNG_ST_STOPPED              ? 503
                    : lng__pending_requests() >= lng__max_pending          ? 503
                    : ipc && strcmp(method, "POST") != 0                   ? 405
                                                                           : 0;
    if (refusal) {
        refuse(request, refusal, ipc);
        return;
    }

    GByteArray *body = read_body(request, lng__max_ipc_body);
    if (body->len > lng__max_ipc_body) { /* RT#14: never reaches Rattle */
        g_byte_array_unref(body);
        refuse(request, 413, ipc);
        return;
    }
    if (!requests) requests = g_hash_table_new(g_direct_hash, g_direct_equal);
    uint64_t id = next_request++;
    Request *pending = g_new(Request, 1);
    *pending = (Request){g_object_ref(request), webview->handle, webview->generation, ipc};
    g_hash_table_insert(requests, GSIZE_TO_POINTER(id), pending);

    /* For IPC, the frame is the Referer. JS can only blank it or name another same-origin URL,
     * so the main-frame flag is advisory; the Origin header (set by WebKit) is the boundary. */
    const char *frame = ipc ? header(request, "Referer") : uri;
    const char *page = webkit_web_view_get_uri(view);
    const char *origin = header(request, "Origin");
    lng__queue_event(&(LngEvent){
        .kind = ipc ? LNG_EV_IPC_MESSAGE : LNG_EV_SCHEME_REQUEST, .handle = webview->handle, .id = id,
        .generation = webview->generation, .flags = ipc && same_page_ignoring_fragment(frame, page) ? LNG_F_MAIN_FRAME : 0,
        .uri = (const uint8_t *)frame, .uri_len = strlen(frame),
        .origin = (const uint8_t *)origin, .origin_len = strlen(origin),
        .method = (const uint8_t *)method, .method_len = strlen(method),
        .data = body->data, .data_len = body->len});
    g_byte_array_unref(body);
}

void lng__scheme_register(WebKitWebContext *context) {
    webkit_web_context_register_uri_scheme(context, "long", on_request, NULL, NULL);
    WebKitSecurityManager *security = webkit_web_context_get_security_manager(context);
    webkit_security_manager_register_uri_scheme_as_secure(security, "long");
    webkit_security_manager_register_uri_scheme_as_cors_enabled(security, "long"); /* RT#9 */
}

static void drop(gpointer key, Request *pending, guint status) {
    g_hash_table_remove(requests, key);
    refuse(pending->request, status, pending->ipc);
    g_object_unref(pending->request);
    g_free(pending);
}

void lng__requests_cancel(uint64_t webview) {
    if (!requests) return;
    GList *keys = g_hash_table_get_keys(requests);
    for (GList *key = keys; key; key = key->next) {
        Request *pending = g_hash_table_lookup(requests, key->data);
        if (!webview || pending->webview == webview) drop(key->data, pending, 503);
    }
    g_list_free(keys);
}

static int valid_header(const LngHeader *h) {
    if (h->name_len == 0 || !lng__valid_text(h->name, h->name_len) || !lng__valid_text(h->value, h->value_len)) return 0;
    for (size_t i = 0; i < h->name_len; i++)
        if (h->name[i] <= ' ' || h->name[i] == ':' || h->name[i] == 0x7f) return 0;
    for (size_t i = 0; i < h->value_len; i++)
        if (h->value[i] == '\r' || h->value[i] == '\n') return 0;
    return 1;
}

int32_t lng_scheme_respond(uint64_t id, uint32_t status, const uint8_t *mime, size_t mime_len, const LngHeader *headers,
                           size_t header_count, const uint8_t *body, size_t body_len) {
    int32_t rc = lng__check(LNG_IN_LIVE);
    if (rc) return rc;
    if (status < 100 || status > 599) return lng__fail(LNG_E_INVALID, "status %u out of range", status);
    if (!lng__valid_text(mime, mime_len)) return lng__fail(LNG_E_INVALID, "mime is not UTF-8 text");
    if ((header_count && !headers) || (body_len && !body)) return lng__fail(LNG_E_INVALID, "NULL with non-zero length");
    for (size_t i = 0; i < header_count; i++)
        if (!valid_header(&headers[i])) return lng__fail(LNG_E_INVALID, "header %zu is malformed", i);
    Request *pending = requests ? g_hash_table_lookup(requests, GSIZE_TO_POINTER(id)) : NULL;
    if (!pending) return lng__fail(LNG_E_GONE, "request %llu is not pending", (unsigned long long)id);
    LngWebview *webview = lng__handle_get(pending->webview, LNG_KIND_WEBVIEW);
    if (pending->ipc && (!webview || webview->generation != pending->generation)) { /* RT#5 */
        drop(GSIZE_TO_POINTER(id), pending, 503);
        return lng__fail(LNG_E_GONE, "request %llu is from a previous page", (unsigned long long)id);
    }

    SoupMessageHeaders *soup = soup_message_headers_new(SOUP_MESSAGE_HEADERS_RESPONSE);
    for (size_t i = 0; i < header_count; i++) {
        char *name = g_strndup((const char *)headers[i].name, headers[i].name_len);
        char *value = g_strndup((const char *)headers[i].value, headers[i].value_len);
        soup_message_headers_append(soup, name, value);
        g_free(name);
        g_free(value);
    }
    char *type = mime_len ? g_strndup((const char *)mime, mime_len) : g_strdup("application/octet-stream");
    g_hash_table_remove(requests, GSIZE_TO_POINTER(id));
    finish(pending->request, status, type, soup, body, body_len, pending->ipc);
    g_free(type);
    g_object_unref(pending->request);
    g_free(pending);
    return LNG_OK;
}
