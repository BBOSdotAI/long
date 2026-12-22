// Lifecycle: lng_init / lng_run / lng_quit / lng_shutdown, limits, and the shared guards.
#include "internal.h"

#include <pthread.h>

uint64_t lng__max_ipc_body = 1u << 20;
uint32_t lng__max_pending = 256;

static gint state = LNG_ST_NEW; /* read from any thread by post_to_main */
static pthread_t main_thread;
static LngEventFn event_handler;
static void *event_user;

LngState lng__state(void) { return (LngState)g_atomic_int_get(&state); }

static void set_state(LngState next) { g_atomic_int_set(&state, next); }

int32_t lng__check(unsigned allowed_states) {
    LngState now = lng__state();
    if (now == LNG_ST_STOPPED) return lng__fail(LNG_E_STOPPED, "long-platform is shut down");
    if (now != LNG_ST_NEW && !pthread_equal(pthread_self(), main_thread))
        return lng__fail(LNG_E_THREAD, "call from a thread other than the one that called lng_init");
    if (!(allowed_states & (1u << now))) return lng__fail(LNG_E_STATE, "not allowed in lifecycle state %d", (int)now);
    return LNG_OK;
}

int lng__valid_text(const uint8_t *text, size_t len) {
    if (len == 0) return 1;
    if (!text || memchr(text, 0, len)) return 0;
    return g_utf8_validate((const char *)text, (gssize)len, NULL);
}

int32_t lng_init(void) {
    int32_t rc = lng__check(LNG_IN_NEW);
    if (rc) return rc;
    if (webkit_get_major_version() < 2 || (webkit_get_major_version() == 2 && webkit_get_minor_version() < 40))
        return lng__fail(LNG_E_PLATFORM, "WebKitGTK %u.%u is older than the required 2.40", webkit_get_major_version(),
                         webkit_get_minor_version());
    if (!gtk_init_check(NULL, NULL)) return lng__fail(LNG_E_PLATFORM, "GTK could not open a display");
    main_thread = pthread_self();
    lng__crash_report_install();
    lng__scheme_register(webkit_web_context_get_default());
    set_state(LNG_ST_READY);
    return LNG_OK;
}

int32_t lng_set_event_handler(LngEventFn handler, void *user) {
    int32_t rc = lng__check(LNG_IN_READY);
    if (rc) return rc;
    if (!handler) return lng__fail(LNG_E_INVALID, "event handler is NULL");
    event_handler = handler;
    event_user = user;
    return LNG_OK;
}

int32_t lng_set_limits(uint64_t max_ipc_body, uint32_t max_pending_requests) {
    int32_t rc = lng__check(LNG_IN_READY);
    if (rc) return rc;
    if (max_ipc_body == 0 || max_pending_requests == 0) return lng__fail(LNG_E_INVALID, "limits must be non-zero");
    lng__max_ipc_body = max_ipc_body;
    lng__max_pending = max_pending_requests;
    return LNG_OK;
}

int32_t lng_run(void) {
    int32_t rc = lng__check(LNG_IN_READY);
    if (rc) return rc;
    set_state(LNG_ST_RUNNING);
    lng__dispatch_start(event_handler, event_user);
    lng__queue_event(&(LngEvent){.kind = LNG_EV_APP_READY});
    gtk_main();
    set_state(LNG_ST_READY);
    return LNG_OK;
}

int32_t lng_quit(void) {
    int32_t rc = lng__check(LNG_IN_RUNNING);
    if (rc) return rc;
    gtk_main_quit();
    return LNG_OK;
}

int32_t lng_shutdown(void) {
    int32_t rc = lng__check(LNG_IN_READY);
    if (rc) return rc;
    set_state(LNG_ST_STOPPED);  /* S2 */
    lng__dispatch_set_stopped();
    lng__requests_cancel(0);    /* S3 */
    lng__decisions_cancel(0);
    lng__dialogs_cancel_all();
    lng__tray_shutdown();       /* before pump so GDBus cleanup completes under LSan (RTv2#11) */
    lng__windows_destroy_all(); /* S4: their events are dropped, state is STOPPED */
    while (gtk_events_pending()) gtk_main_iteration_do(FALSE);
    lng__dispatch_stop();       /* S5, S6 */
    event_handler = NULL;
    event_user = NULL;
    return LNG_OK;
}
