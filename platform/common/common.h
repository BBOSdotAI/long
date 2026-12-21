/* Platform-independent pieces of long-platform: handle table and error plumbing.
 * Everything here is main-thread only except lng__fail / lng_last_error (thread-local). */
#ifndef LNG_COMMON_H
#define LNG_COMMON_H

#include "lng_platform.h"

#include <stddef.h>
#include <stdint.h>

enum { LNG_KIND_WINDOW = 1, LNG_KIND_WEBVIEW = 2 };

/* Returns a non-zero handle, or 0 if out of memory. */
uint64_t lng__handle_add(int kind, void *object);
/* NULL if the handle is 0, dead, or of another kind. */
void *lng__handle_get(uint64_t handle, int kind);
void lng__handle_remove(uint64_t handle);
size_t lng__handle_live(void);
/* Calls visit for each live handle of the kind; visit may remove that handle. */
void lng__handle_each(int kind, void (*visit)(uint64_t handle, void *object));

/* Records a thread-local message and returns code. */
int32_t lng__fail(int32_t code, const char *format, ...) __attribute__((format(printf, 2, 3)));

#endif
