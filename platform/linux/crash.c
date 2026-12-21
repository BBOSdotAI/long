// Last words when Rattle code traps. A Rattle panic is SIGILL and a stack overflow SIGTRAP, and
// neither prints anything in a plain (non-Rust-dialect) crate, so C names what was being handled.
#include "internal.h"

#include <signal.h>
#include <unistd.h>

volatile sig_atomic_t lng__running_kind;

static const int SIGNALS[2] = {SIGILL, SIGTRAP};
static struct sigaction previous[2];
static char alternate_stack[64 * 1024]; /* a stack overflow leaves no room on the faulting stack */

static const char *const KIND_NAMES[] = {"",           "APP_READY",   "WINDOW_CLOSE_REQUESTED", "WINDOW_RESIZED",
                                         "WINDOW_DESTROYED", "WEBVIEW_DESTROYED", "IPC_MESSAGE",
                                         "NAVIGATION_REQUEST", "SCHEME_REQUEST"};

static void say(const char *text) { /* async-signal-safe */
    ssize_t ignored = write(2, text, strlen(text));
    (void)ignored;
}

static void on_trap(int sig) {
    say(sig == SIGILL ? "long: fatal: SIGILL, a panic in Rattle code" : "long: fatal: SIGTRAP, a Rattle trap or stack overflow");
    sig_atomic_t kind = lng__running_kind;
    if (kind == LNG_RUNNING_TASK) say(", in a posted task");
    else if (kind > 0 && kind <= (sig_atomic_t)LNG_EV_SCHEME_REQUEST) { say(", while handling "); say(KIND_NAMES[kind]); }
    say("\n");
    for (int i = 0; i < 2; i++)
        if (SIGNALS[i] == sig) sigaction(sig, &previous[i], NULL);
    raise(sig); /* pending until return, then delivered under the previous action: the usual core dump */
}

void lng__crash_report_install(void) {
    stack_t stack = {.ss_sp = alternate_stack, .ss_size = sizeof alternate_stack};
    sigaltstack(&stack, NULL);
    struct sigaction action = {.sa_handler = on_trap, .sa_flags = SA_ONSTACK};
    sigemptyset(&action.sa_mask);
    for (int i = 0; i < 2; i++) sigaction(SIGNALS[i], &action, &previous[i]);
}
