// Unit tests for the handle table and the thread-local last error. No GTK.
#include "../../common/common.h"

#include "check.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>

static int visited;
static void count(uint64_t handle, void *object) {
    (void)handle, (void)object;
    visited++;
}

static void *other_thread(void *unused) {
    (void)unused;
    uint8_t buf[64];
    CHECK(lng_last_error(buf, sizeof buf) == 0); /* thread-local: main's error is not visible */
    lng__fail(LNG_E_INVALID, "from thread");
    CHECK(lng_last_error(buf, sizeof buf) == strlen("from thread"));
    return NULL;
}

int main(void) {
    int a, b;
    CHECK(lng__handle_get(0, LNG_KIND_WINDOW) == NULL);
    uint64_t first = lng__handle_add(LNG_KIND_WINDOW, &a);
    uint64_t second = lng__handle_add(LNG_KIND_WEBVIEW, &b);
    CHECK(first && second && first != second);
    CHECK(lng__handle_get(first, LNG_KIND_WINDOW) == &a);
    CHECK(lng__handle_get(first, LNG_KIND_WEBVIEW) == NULL); /* wrong kind */
    CHECK(lng__handle_live() == 2);

    lng__handle_remove(first);
    lng__handle_remove(first); /* second remove is a no-op */
    CHECK(lng__handle_get(first, LNG_KIND_WINDOW) == NULL);
    CHECK(lng__handle_live() == 1);

    uint64_t reused = lng__handle_add(LNG_KIND_WINDOW, &b);
    CHECK((uint32_t)reused == (uint32_t)first && reused != first); /* same slot, new generation */
    CHECK(lng__handle_get(first, LNG_KIND_WINDOW) == NULL);

    for (int i = 0; i < 100; i++) CHECK(lng__handle_add(LNG_KIND_WINDOW, &a)); /* table grows */
    lng__handle_each(LNG_KIND_WINDOW, count);
    CHECK(visited == 101 && lng__handle_live() == 102);

    uint8_t buf[8];
    CHECK(lng__fail(LNG_E_GONE, "window %d does not exist", 42) == LNG_E_GONE);
    size_t full = lng_last_error(buf, sizeof buf);
    CHECK(full == strlen("window 42 does not exist") && memcmp(buf, "window 4", 8) == 0);
    pthread_t thread;
    pthread_create(&thread, NULL, other_thread, NULL);
    pthread_join(thread, NULL);
    CHECK(lng_last_error(NULL, 0) == full);
    CHECK(lng_abi_version() == ((LNG_ABI_MAJOR << 16) | LNG_ABI_MINOR));
    puts("handles-test ok");
    return 0;
}
