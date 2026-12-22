/* Shared state of the Linux long-platform (GTK3 + WebKitGTK 4.1). Main thread only unless noted. */
#ifndef LNG_LINUX_INTERNAL_H
#define LNG_LINUX_INTERNAL_H

#include "../common/common.h"

#include <signal.h>
#include <string.h>
#include <webkit2/webkit2.h>

typedef enum { LNG_ST_NEW, LNG_ST_READY, LNG_ST_RUNNING, LNG_ST_STOPPED } LngState;

#define LNG_IN_NEW (1u << LNG_ST_NEW)
#define LNG_IN_READY (1u << LNG_ST_READY)
#define LNG_IN_RUNNING (1u << LNG_ST_RUNNING)
#define LNG_IN_LIVE (LNG_IN_READY | LNG_IN_RUNNING)

typedef struct {
    GtkWidget *widget;
    GtkWidget *vbox;
    GtkWidget *menubar;
    GtkAccelGroup *accel_group;
    uint64_t handle;
    uint64_t webview; /* 0 if none */
    int width, height;
} LngWindow;

typedef struct {
    WebKitWebView *view;
    uint64_t handle;
    uint64_t window;
    uint64_t generation; /* bumped on each committed main-frame load */
} LngWebview;

extern uint64_t lng__max_ipc_body;
extern uint32_t lng__max_pending;

/* app.c */
LngState lng__state(void); /* any thread */
/* LNG_OK if on the main thread and in one of the allowed states, else an error code. */
int32_t lng__check(unsigned allowed_states);
int lng__valid_text(const uint8_t *text, size_t len); /* UTF-8, no NUL; NULL ok only if len 0 */
static inline char *lng__dup_text(const uint8_t *text, size_t len) {
    return len ? g_strndup((const char *)text, len) : g_strdup("");
}

/* dispatch.c. Text fields are copied, so callers pass borrowed pointers (NULL allowed if len 0). */
void lng__queue_event(const LngEvent *event);
void lng__dispatch_start(LngEventFn handler, void *user);
void lng__dispatch_stop(void); /* S2-S6 part: discard events, cancel tasks, clear handler */
void lng__dispatch_set_stopped(void); /* any thread: post_to_main refuses from now on */

/* crash.c. The event kind whose handler runs now, LNG_RUNNING_TASK for a task, or 0; read by the
 * SIGILL/SIGTRAP handler that prints a line before the process dies. */
#define LNG_RUNNING_TASK 100
extern _Thread_local volatile sig_atomic_t lng__running_kind;
void lng__crash_report_install(void); /* main thread, in lng_init */

/* window.c */
void lng__windows_destroy_all(void);

/* webview.c */
LngWebview *lng__webview_of_view(WebKitWebView *view);
WebKitWebView *lng__test_view(uint64_t handle); /* tests only: inspect settings */
void lng__decisions_cancel(uint64_t webview); /* 0 = all */

/* scheme.c */
void lng__scheme_register(WebKitWebContext *context);
void lng__requests_cancel(uint64_t webview); /* 0 = all; answers 503 */
size_t lng__pending_requests(void);

/* dialog.c */
void lng__dialogs_cancel_for_window(uint64_t window);
void lng__dialogs_cancel_all(void);

/* menu.c */
int32_t lng__validate_menu_items(const LngMenuItem *items, size_t count);

/* tray.c & dbusmenu.c */
void lng__tray_shutdown(void);
guint lng__dbusmenu_export(GDBusConnection *bus, const LngMenuItem *items, size_t count, GError **error);
void lng__dbusmenu_unexport(GDBusConnection *bus, guint reg_id);

#endif
