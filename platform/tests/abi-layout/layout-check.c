// C side of the ABI layout test: compares struct sizes with Rattle's and exchanges known values
// in both directions, so a field order or width mismatch shows up as a wrong value.
#include "../../include/lng_platform.h"

#include <string.h>

uint32_t lng_test_sizes(size_t event, size_t header, size_t window_options, size_t webview_options) {
    return event == sizeof(LngEvent) && header == sizeof(LngHeader) &&
           window_options == sizeof(LngWindowOptions) && webview_options == sizeof(LngWebviewOptions);
}

static const uint8_t URI[] = "long://app/x", ORIGIN[] = "long://app", METHOD[] = "POST", DATA[] = "{}";

void lng_test_fill_event(LngEvent *event) {
    *event = (LngEvent){
        .kind = LNG_EV_IPC_MESSAGE, .flags = LNG_F_MAIN_FRAME, .handle = 0x1111222233334444u,
        .id = 0x5555666677778888u, .generation = 9, .width = 640, .height = 480,
        .action = LNG_NAV_REDIRECT, .reserved = 0,
        .uri = URI, .uri_len = sizeof URI - 1, .origin = ORIGIN, .origin_len = sizeof ORIGIN - 1,
        .method = METHOD, .method_len = sizeof METHOD - 1, .data = DATA, .data_len = sizeof DATA - 1,
    };
}

static int same(const uint8_t *bytes, size_t len, const char *text) {
    return len == strlen(text) && memcmp(bytes, text, len) == 0;
}

// Same layout as lng_scheme_respond's tail: (headers, count), then a struct passed by pointer.
uint32_t lng_test_read(const LngHeader *headers, size_t count, const LngWindowOptions *window,
                       const LngWebviewOptions *webview) {
    return count == 2 && same(headers[0].name, headers[0].name_len, "Content-Security-Policy") &&
           same(headers[0].value, headers[0].value_len, "default-src 'self'") &&
           same(headers[1].name, headers[1].name_len, "X-Empty") && headers[1].value != NULL &&
           headers[1].value_len == 0 && same(window->title, window->title_len, "Long") &&
           window->width == 800 && window->height == 600 &&
           window->flags == (LNG_WINDOW_RESIZABLE | LNG_WINDOW_VISIBLE) &&
           same(webview->url, webview->url_len, "long://app/index.html") && webview->flags == LNG_WEBVIEW_DEVTOOLS;
}
