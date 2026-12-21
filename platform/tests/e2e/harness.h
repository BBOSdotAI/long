/* C-only demo harness: plays the Rattle runtime's part over the real ABI, under xvfb. */
#ifndef LNG_HARNESS_H
#define LNG_HARNESS_H

#include "../../linux/internal.h"
#include "../c/check.h"

#define ROUNDTRIPS 10000
#define BODY_LIMIT 65536

typedef struct {
    uint64_t window, webview;
    int echoed, counted, pushed, big_refused, after_nav, second_page, done;
    int frame_reports, frame_had_bridge, cross_origin_requests, cross_had_bridge, main_frame_flags;
    int denied_navigations, navigation_events, held_reply_gone, stale_post_gone, hash_main_frame, committed_events;
    uint64_t held_request, held_generation;
} Harness;

extern Harness harness;

/* harness-checks.c */
void harness_on_ipc(const LngEvent *event);
void harness_final_checks(void);

/* harness.c */
void respond(uint64_t request, uint32_t status, const char *mime, const char *body);

#endif
