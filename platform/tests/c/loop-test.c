// Lifecycle, post_to_main, window close gating and shutdown (rules D1-D6, S1-S6). Needs a display.
#include "../../linux/internal.h"
#include "check.h"

#include <pthread.h>

#define TASKS 1000

static pthread_t main_thread;
static int depth, ready_events, ran, out_of_order, cancelled, close_requests;
static uint64_t window;
static int destroyed_inside_handler, destroyed;

static void task(void *user, uint32_t was_cancelled) {
    if (was_cancelled) { cancelled++; return; }
    if (!pthread_equal(pthread_self(), main_thread) || (intptr_t)user != ran) out_of_order++;
    if (++ran == TASKS) gtk_window_close(GTK_WINDOW(((LngWindow *)lng__handle_get(window, LNG_KIND_WINDOW))->widget));
}

static void *poster(void *unused) {
    (void)unused;
    CHECK(lng_window_set_size(window, 10, 10) == LNG_E_THREAD);
    for (intptr_t i = 0; i < TASKS; i++) CHECK(lng_post_to_main(task, (void *)i) == LNG_OK);
    return NULL;
}

static void on_event(const LngEvent *event, void *user) {
    CHECK(user == &depth);
    CHECK(++depth == 1); /* D4: never re-entered */
    switch (event->kind) {
    case LNG_EV_APP_READY: {
        ready_events++;
        const uint8_t title[] = "loop-test";
        CHECK(lng_window_create(&(LngWindowOptions){.title = title, .title_len = sizeof title - 1, .width = 32768},
                                &window) == LNG_E_INVALID);
        CHECK(lng_window_create(&(LngWindowOptions){.title = title, .title_len = sizeof title - 1, .height = 40000},
                                &window) == LNG_E_INVALID);
        CHECK(lng_window_create(&(LngWindowOptions){.title = title, .title_len = sizeof title - 1,
                                                    .flags = LNG_WINDOW_VISIBLE},
                                &window) == LNG_OK);
        pthread_t thread;
        CHECK(pthread_create(&thread, NULL, poster, NULL) == 0);
        pthread_detach(thread);
        break;
    }
    case LNG_EV_WINDOW_CLOSE_REQUESTED:
        close_requests++;
        CHECK(event->handle == window);
        CHECK(lng_window_set_title(window, (const uint8_t *)"still open", 10) == LNG_OK); /* D6 */
        CHECK(lng_window_destroy(window) == LNG_OK); /* GTK emits destroy synchronously here */
        destroyed_inside_handler = destroyed;      /* D1: the event must not have been delivered yet */
        CHECK(lng_window_destroy(window) == LNG_E_GONE);
        break;
    case LNG_EV_WINDOW_DESTROYED:
        destroyed++;
        CHECK(lng_window_set_title(window, (const uint8_t *)"x", 1) == LNG_E_GONE);
        CHECK(lng__handle_live() == 0);
        CHECK(lng_quit() == LNG_OK);
        break;
    }
    depth--;
}

int main(void) {
    main_thread = pthread_self();
    CHECK(lng_post_to_main(task, NULL) == LNG_E_STATE);
    CHECK(lng_init() == LNG_OK);
    CHECK(lng_init() == LNG_E_STATE);
    CHECK(lng_quit() == LNG_E_STATE);
    CHECK(lng_set_event_handler(NULL, NULL) == LNG_E_INVALID);
    CHECK(lng_set_event_handler(on_event, &depth) == LNG_OK);
    CHECK(lng_run() == LNG_OK);

    CHECK(ready_events == 1 && ran == TASKS && out_of_order == 0);
    CHECK(close_requests == 1 && destroyed == 1 && destroyed_inside_handler == 0);

    for (intptr_t i = 0; i < 3; i++) CHECK(lng_post_to_main(task, (void *)i) == LNG_OK);
    CHECK(lng_shutdown() == LNG_OK);
    CHECK(cancelled == 3 && ran == TASKS); /* S5 */
    CHECK(lng_post_to_main(task, NULL) == LNG_E_STOPPED); /* S2 */
    CHECK(lng_window_create(&(LngWindowOptions){0}, &window) == LNG_E_STOPPED);
    CHECK(lng_shutdown() == LNG_E_STOPPED);
    CHECK(cancelled == 3);
    puts("loop-test ok");
    return 0;
}
