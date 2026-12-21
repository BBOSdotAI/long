// IPC commands of the harness page, the way the Rattle runtime would answer them, and the final
// assertions. The envelope is parsed by position: the bridge always emits {"id","cmd","args"}.
#include "harness.h"

static char *field(const LngEvent *event, const char *key) {
    char *body = g_strndup((const char *)event->data, event->data_len);
    char *start = strstr(body, key), *value = NULL;
    if (start) {
        start += strlen(key);
        char *end = strchr(start, '"');
        if (end) value = g_strndup(start, (gsize)(end - start));
    }
    g_free(body);
    return value ? value : g_strdup("");
}

static char *args_of(const LngEvent *event) {
    char *body = g_strndup((const char *)event->data, event->data_len);
    char *start = strstr(body, "\"args\":");
    char *args = start ? g_strndup(start + 7, strlen(start + 7) - 1) : g_strdup("null");
    g_free(body);
    return args;
}

static void reply(const LngEvent *event, const char *id, const char *data) {
    char *body = g_strdup_printf("{\"id\":\"%s\",\"ok\":true,\"data\":%s}", id, data);
    respond(event->id, 200, "application/json", body);
    g_free(body);
}

static int same(const LngEvent *event, const uint8_t *text, size_t len, const char *expected) {
    (void)event;
    return len == strlen(expected) && memcmp(text, expected, len) == 0;
}

void harness_on_ipc(const LngEvent *event) {
    char *id = field(event, "\"id\":\""), *cmd = field(event, "\"cmd\":\""), *args = args_of(event);
    if (!same(event, event->origin, event->origin_len, "long://app")) {
        /* RT#4: what the runtime's origin check does; the cross-origin frame lands here */
        CHECK(same(event, event->origin, event->origin_len, "long://other") && strcmp(cmd, "cross-report") == 0);
        harness.cross_origin_requests++;
        harness.cross_had_bridge = strcmp(args, "{\"bridge\":\"undefined\"}") != 0;
        respond(event->id, 403, "text/plain", "origin not allowed");
        goto out;
    }
    if (event->flags & LNG_F_MAIN_FRAME) harness.main_frame_flags++;

    if (strcmp(cmd, "echo") == 0) harness.echoed++, reply(event, id, args);
    else if (strcmp(cmd, "count") == 0) {
        char *next = g_strdup_printf("%ld", strtol(args, NULL, 10) + 1);
        harness.counted++;
        reply(event, id, next);
        g_free(next);
    } else if (strcmp(cmd, "push-me") == 0) {
        reply(event, id, "null");
        CHECK(lng_webview_post_message(harness.webview, event->generation + 1, (const uint8_t *)"x", 1) == LNG_E_GONE);
        const char pushed[] = "pushed \"quote\"";
        CHECK(lng_webview_post_message(harness.webview, event->generation, (const uint8_t *)pushed, sizeof pushed - 1) ==
              LNG_OK);
    } else if (strcmp(cmd, "pushed") == 0) {
        harness.pushed = strcmp(args, "\"pushed \\\"quote\\\"\"") == 0;
        reply(event, id, "null");
    } else if (strcmp(cmd, "big-refused") == 0) {
        harness.big_refused = strstr(args, "413") != NULL;
        reply(event, id, "null");
    } else if (strcmp(cmd, "after-nav") == 0) {
        harness.after_nav = strcmp(args, "\"long://app/index.html\"") == 0;
        reply(event, id, "null");
    } else if (strcmp(cmd, "hash-echo") == 0) {
        CHECK((event->flags & LNG_F_MAIN_FRAME) != 0);
        harness.hash_main_frame = 1;
        reply(event, id, args);
    } else if (strcmp(cmd, "frame-report") == 0) {
        harness.frame_reports++;
        harness.frame_had_bridge = strcmp(args, "{\"bridge\":\"undefined\"}") != 0;
        reply(event, id, "null");
    } else if (strcmp(cmd, "hold") == 0) {
        harness.held_request = event->id; /* answered only after the page reloads */
        harness.held_generation = event->generation;
    } else if (strcmp(cmd, "reload-me") == 0) {
        reply(event, id, "null");
        const uint8_t url[] = "long://app/index.html?second";
        CHECK(lng_webview_navigate(harness.webview, url, sizeof url - 1) == LNG_OK);
    } else if (strcmp(cmd, "second-page") == 0) {
        CHECK(event->generation > harness.held_generation);
        CHECK(strcmp(args, "{\"bridge\":true}") == 0);
        int32_t stale = lng_scheme_respond(harness.held_request, 200, NULL, 0, NULL, 0, NULL, 0);
        harness.held_reply_gone = stale == LNG_E_GONE; /* RT#5 */
        harness.stale_post_gone =
            lng_webview_post_message(harness.webview, harness.held_generation, (const uint8_t *)"x", 1) == LNG_E_GONE;
        harness.second_page = 1;
        reply(event, id, "null");
        CHECK(lng_window_destroy(harness.window) == LNG_OK);
    } else {
        fprintf(stderr, "unexpected command %s: %s\n", cmd, args);
        exit(3);
    }
out:
    g_free(id), g_free(cmd), g_free(args);
}

void harness_final_checks(void) {
    CHECK(harness.echoed == 1);
    CHECK(harness.counted == ROUNDTRIPS);
    CHECK(harness.pushed);
    CHECK(harness.big_refused);
    CHECK(harness.after_nav && harness.denied_navigations >= 1);
    CHECK(harness.hash_main_frame == 1);
    CHECK(harness.frame_reports >= 1 && !harness.frame_had_bridge); /* the second page loads the frames again */
    CHECK(harness.cross_origin_requests >= 1 && !harness.cross_had_bridge);
    CHECK(harness.held_reply_gone && harness.stale_post_gone && harness.second_page);
    CHECK(harness.committed_events >= 2);
    CHECK(harness.main_frame_flags > ROUNDTRIPS);
}
