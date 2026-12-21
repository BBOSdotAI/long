/* long-platform ABI v0.1: the C layer under the Rattle runtime.
 * Rules (threads, ownership, delivery, shutdown) are normative in docs/abi/long-platform.md.
 * Rattle FFI limits shape this header: no unions, no enums (kinds are uint32_t),
 * structs carry raw pointer + length pairs that are never NULL. */
#ifndef LNG_PLATFORM_H
#define LNG_PLATFORM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LNG_ABI_MAJOR 0u
#define LNG_ABI_MINOR 2u

/* Status codes. Every int32_t-returning call uses these; details via lng_last_error. */
#define LNG_OK 0
#define LNG_E_INVALID (-1)  /* bad argument, unknown kind, malformed UTF-8 */
#define LNG_E_GONE (-2)     /* handle, request or decision no longer exists */
#define LNG_E_STOPPED (-3)  /* lng_shutdown has run */
#define LNG_E_THREAD (-4)   /* main-thread-only call from another thread */
#define LNG_E_STATE (-5)    /* call not allowed in the current lifecycle state */
#define LNG_E_LIMIT (-6)    /* a configured limit would be exceeded */
#define LNG_E_PLATFORM (-7) /* the toolkit or OS failed */

/* LngEvent.kind */
#define LNG_EV_APP_READY 1u
#define LNG_EV_WINDOW_CLOSE_REQUESTED 2u
#define LNG_EV_WINDOW_RESIZED 3u
#define LNG_EV_WINDOW_DESTROYED 4u
#define LNG_EV_WEBVIEW_DESTROYED 5u
#define LNG_EV_IPC_MESSAGE 6u
#define LNG_EV_NAVIGATION_REQUEST 7u
#define LNG_EV_SCHEME_REQUEST 8u
#define LNG_EV_WEBVIEW_COMMITTED 9u

/* LngEvent.flags */
#define LNG_F_MAIN_FRAME 1u

/* LngEvent.action, for LNG_EV_NAVIGATION_REQUEST */
#define LNG_NAV_OTHER 0u
#define LNG_NAV_LINK 1u
#define LNG_NAV_REDIRECT 2u
#define LNG_NAV_NEW_WINDOW 3u

/* LngWindowOptions.flags */
#define LNG_WINDOW_RESIZABLE 1u
#define LNG_WINDOW_VISIBLE 2u

/* LngWebviewOptions.flags */
#define LNG_WEBVIEW_DEVTOOLS 1u

/* One event. Pointers are valid only during the handler call; empty text has len 0 and a
 * non-NULL pointer. Fields a kind does not use are zero. Size 112, no implicit padding. */
typedef struct LngEvent {
    uint32_t kind;
    uint32_t flags;
    uint64_t handle;     /* window or webview */
    uint64_t id;         /* request id (IPC, scheme) or decision id (navigation) */
    uint64_t generation; /* webview navigation generation */
    uint32_t width;      /* WINDOW_RESIZED */
    uint32_t height;
    uint32_t action;     /* NAVIGATION_REQUEST: LNG_NAV_* */
    uint32_t reserved;
    const uint8_t *uri;    /* request, navigation target or frame URI */
    size_t uri_len;
    const uint8_t *origin; /* IPC: Origin header as set by WebKit */
    size_t origin_len;
    const uint8_t *method; /* SCHEME_REQUEST: HTTP method */
    size_t method_len;
    const uint8_t *data;   /* IPC / SCHEME_REQUEST body */
    size_t data_len;
} LngEvent;

typedef struct LngHeader {
    const uint8_t *name;
    size_t name_len;
    const uint8_t *value;
    size_t value_len;
} LngHeader;

typedef struct LngWindowOptions {
    const uint8_t *title;
    size_t title_len;
    uint32_t width;
    uint32_t height;
    uint32_t flags;
    uint32_t reserved;
} LngWindowOptions;

typedef struct LngWebviewOptions {
    const uint8_t *url;
    size_t url_len;
    uint32_t flags;
    uint32_t reserved;
} LngWebviewOptions;

typedef void (*LngEventFn)(const LngEvent *event, void *user);
/* cancelled is 1 when lng_shutdown drops the task: free user and do nothing else. */
typedef void (*LngTaskFn)(void *user, uint32_t cancelled);

/* Version and errors: any thread. */
uint32_t lng_abi_version(void); /* (LNG_ABI_MAJOR << 16) | LNG_ABI_MINOR */
size_t lng_last_error(uint8_t *buf, size_t buf_len);

/* Lifecycle: main thread (the one that called lng_init) unless noted. */
int32_t lng_init(void);
int32_t lng_set_event_handler(LngEventFn handler, void *user);
int32_t lng_set_limits(uint64_t max_ipc_body, uint32_t max_pending_requests);
int32_t lng_run(void);
int32_t lng_quit(void);
int32_t lng_post_to_main(LngTaskFn task, void *user); /* any thread */
int32_t lng_shutdown(void);

/* Windows. */
int32_t lng_window_create(const LngWindowOptions *options, uint64_t *out_window);
int32_t lng_window_set_title(uint64_t window, const uint8_t *title, size_t title_len);
int32_t lng_window_set_size(uint64_t window, uint32_t width, uint32_t height);
int32_t lng_window_set_visible(uint64_t window, uint32_t visible);
int32_t lng_window_destroy(uint64_t window);

/* Webviews: one per window in v0; it dies with its window. */
int32_t lng_webview_create(uint64_t window, const LngWebviewOptions *options, uint64_t *out_webview);
int32_t lng_webview_navigate(uint64_t webview, const uint8_t *url, size_t url_len);
int32_t lng_webview_post_message(uint64_t webview, uint64_t generation, const uint8_t *message, size_t message_len);
int32_t lng_navigation_decide(uint64_t decision, uint32_t allow);

/* Answers an LNG_EV_SCHEME_REQUEST or LNG_EV_IPC_MESSAGE exactly once. */
int32_t lng_scheme_respond(uint64_t request, uint32_t status, const uint8_t *mime, size_t mime_len,
                           const LngHeader *headers, size_t header_count, const uint8_t *body, size_t body_len);

#ifdef __cplusplus
}
#endif

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L && UINTPTR_MAX == UINT64_MAX
/* platform/lng-sys/src/lib.rt mirrors these; platform/tests/abi-layout checks both sides. */
_Static_assert(sizeof(LngEvent) == 112, "LngEvent size");
_Static_assert(offsetof(LngEvent, uri) == 48, "LngEvent.uri offset");
_Static_assert(offsetof(LngEvent, data_len) == 104, "LngEvent.data_len offset");
_Static_assert(sizeof(LngHeader) == 32, "LngHeader size");
_Static_assert(sizeof(LngWindowOptions) == 32, "LngWindowOptions size");
_Static_assert(sizeof(LngWebviewOptions) == 24, "LngWebviewOptions size");
#endif

#endif
