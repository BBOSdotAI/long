// Thread-local last error and the ABI version; both callable from any thread.
#include "common.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static _Thread_local char message[256];
static _Thread_local size_t message_len;

int32_t lng__fail(int32_t code, const char *format, ...) {
    va_list args;
    va_start(args, format);
    int written = vsnprintf(message, sizeof message, format, args);
    va_end(args);
    message_len = written < 0 ? 0 : (size_t)written < sizeof message ? (size_t)written : sizeof message - 1;
    return code;
}

size_t lng_last_error(uint8_t *buf, size_t buf_len) {
    if (buf && buf_len) memcpy(buf, message, message_len < buf_len ? message_len : buf_len);
    return message_len;
}

uint32_t lng_abi_version(void) { return (LNG_ABI_MAJOR << 16) | LNG_ABI_MINOR; }
