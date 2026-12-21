// Demo harness main: serves pages over long://, decides navigations, and checks shutdown.
// Page script drives the scenario; harness-checks.c answers its commands.
#include "harness.h"

Harness harness;

static const char INDEX[] =
    "<!doctype html><html><body><h1>long harness</h1>"
    "<iframe src='long://app/frame.html'></iframe><iframe src='long://other/cross.html'></iframe><script>\n"
    "const call = (cmd, args) => window.__long.invoke(cmd, args);\n"
    "(async () => {\n"
    "  if (location.search === '?second') { await call('second-page', { bridge: !!window.__long }); return; }\n"
    "  const echo = await call('echo', { text: 'hi' });\n"
    "  if (echo.text !== 'hi') throw new Error('echo');\n"
    "  for (let i = 0; i < 10000; i++) if (await call('count', i) !== i + 1) throw new Error('count ' + i);\n"
    "  const got = new Promise((resolve) => window.__long.listen(resolve));\n"
    "  await call('push-me');\n"
    "  await call('pushed', await got);\n"
    "  try { await call('big', 'x'.repeat(70000)); } catch (e) { await call('big-refused', String(e.message)); }\n"
    "  location.href = 'https://blocked.example/';\n"
    "  await new Promise((r) => setTimeout(r, 300));\n"
    "  await call('after-nav', location.href);\n"
    "  location.hash = '#/settings';\n"
    "  if ((await call('hash-echo', location.hash)) !== '#/settings') throw new Error('hash');\n"
    "  call('hold');\n"
    "  await call('reload-me');\n"
    "})().catch((e) => call('error', String(e)));\n"
    "</script></body></html>";

static const char FRAME[] = /* same-origin subframe: no bridge of its own (top frame only) */
    "<!doctype html><script>parent.__long.invoke('frame-report', { bridge: typeof window.__long })</script>";

static const char CROSS[] = /* cross-origin subframe: no bridge, and raw IPC carries its own Origin */
    "<!doctype html><script>fetch('long://ipc/', { method: 'POST', body: JSON.stringify({ id: 'x',"
    " cmd: 'cross-report', args: { bridge: typeof window.__long } }) }).catch(() => {})</script>";

void respond(uint64_t request, uint32_t status, const char *mime, const char *body) {
    const char csp_name[] = "Content-Security-Policy", csp[] = "default-src long: 'unsafe-inline'";
    LngHeader headers[] = {{(const uint8_t *)csp_name, sizeof csp_name - 1, (const uint8_t *)csp, sizeof csp - 1}};
    int32_t rc = lng_scheme_respond(request, status, (const uint8_t *)mime, strlen(mime), headers, 1,
                                    (const uint8_t *)body, strlen(body));
    CHECK(rc == LNG_OK);
}

static int has_prefix(const LngEvent *event, const char *prefix) {
    return event->uri_len >= strlen(prefix) && memcmp(event->uri, prefix, strlen(prefix)) == 0;
}

static void on_event(const LngEvent *event, void *user) {
    (void)user;
    switch (event->kind) {
    case LNG_EV_APP_READY: {
        const uint8_t url[] = "long://app/index.html";
        CHECK(lng_window_create(&(LngWindowOptions){.width = 640, .height = 480, .flags = LNG_WINDOW_VISIBLE},
                                &harness.window) == LNG_OK);
        CHECK(lng_webview_create(harness.window, &(LngWebviewOptions){.url = url, .url_len = sizeof url - 1,
                                                                      .flags = LNG_WEBVIEW_DEVTOOLS},
                                 &harness.webview) == LNG_OK);
        CHECK(lng_webview_post_message(harness.webview, 0, (const uint8_t *)"x", 1) == LNG_E_GONE);
        gboolean devtools = webkit_settings_get_enable_developer_extras(
            webkit_web_view_get_settings(lng__test_view(harness.webview)));
#ifdef LNG_RELEASE
        CHECK(!devtools); /* RT#10: the flag is ignored in release builds */
#else
        CHECK(devtools);
#endif
        break;
    }
    case LNG_EV_NAVIGATION_REQUEST: {
        harness.navigation_events++;
        int allow = has_prefix(event, "long://");
        if (!allow) harness.denied_navigations++;
        CHECK(lng_navigation_decide(event->id, allow) == LNG_OK);
        CHECK(lng_navigation_decide(event->id, allow) == LNG_E_GONE);
        break;
    }
    case LNG_EV_SCHEME_REQUEST:
        if (has_prefix(event, "long://app/index.html")) respond(event->id, 200, "text/html", INDEX);
        else if (has_prefix(event, "long://app/frame.html")) respond(event->id, 200, "text/html", FRAME);
        else if (has_prefix(event, "long://other/cross.html")) respond(event->id, 200, "text/html", CROSS);
        else respond(event->id, 404, "text/plain", "not found");
        break;
    case LNG_EV_IPC_MESSAGE:
        harness_on_ipc(event);
        break;
    case LNG_EV_WEBVIEW_COMMITTED:
        CHECK(event->handle == harness.webview && event->generation >= 1);
        harness.committed_events++;
        break;
    case LNG_EV_WINDOW_DESTROYED:
        CHECK(lng_quit() == LNG_OK);
        break;
    }
}

static gboolean give_up(gpointer unused) {
    (void)unused;
    fprintf(stderr, "harness timed out\n");
    exit(2);
}

int main(void) {
    CHECK(lng_init() == LNG_OK);
    CHECK(lng_set_limits(BODY_LIMIT, 64) == LNG_OK);
    CHECK(lng_set_event_handler(on_event, NULL) == LNG_OK);
    g_timeout_add_seconds(240, give_up, NULL);
    CHECK(lng_run() == LNG_OK);
    harness_final_checks();
    CHECK(lng_shutdown() == LNG_OK);
    CHECK(lng__handle_live() == 0 && lng__pending_requests() == 0);
    printf("harness ok: %d roundtrips, %d navigation events (%d denied)\n", harness.counted,
           harness.navigation_events, harness.denied_navigations);
    return 0;
}
