// C side of the ABI v0.2 layout test: compares all struct sizes and roundtrips field values.
#include "../../include/lng_platform.h"

#include <string.h>

uint32_t lng_test_sizes(size_t event, size_t header, size_t window_options, size_t webview_options,
                        size_t file_dialog, size_t msg_dialog, size_t menu_item, size_t tray_options) {
    return event == sizeof(LngEvent) && header == sizeof(LngHeader) &&
           window_options == sizeof(LngWindowOptions) && webview_options == sizeof(LngWebviewOptions) &&
           file_dialog == sizeof(LngFileDialogOptions) && msg_dialog == sizeof(LngMessageDialogOptions) &&
           menu_item == sizeof(LngMenuItem) && tray_options == sizeof(LngTrayOptions);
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

uint32_t lng_test_read_v02(const LngFileDialogOptions *fd, const LngMessageDialogOptions *md,
                           const LngMenuItem *menu, size_t menu_count, const LngTrayOptions *tray) {
    return fd->kind == LNG_DIALOG_SAVE_FILE && same(fd->title, fd->title_len, "Save") &&
           same(fd->default_path, fd->default_path_len, "/tmp") && same(fd->default_name, fd->default_name_len, "a.txt") &&
           same(fd->filter_name, fd->filter_name_len, "Text") && same(fd->filter_patterns, fd->filter_patterns_len, "*.txt") &&
           md->kind == LNG_MSG_CONFIRM && md->buttons == LNG_BTN_YES_NO &&
           same(md->title, md->title_len, "Ask") && same(md->message, md->message_len, "Proceed?") &&
           menu_count == 1 && menu[0].id == 7 && menu[0].parent_id == 0 && menu[0].kind == LNG_MENU_CHECK &&
           menu[0].flags == (LNG_MENU_ENABLED | LNG_MENU_CHECKED) && same(menu[0].label, menu[0].label_len, "Flag") &&
           same(menu[0].accel, menu[0].accel_len, "<Control>f") && same(tray->title, tray->title_len, "App") &&
           same(tray->tooltip, tray->tooltip_len, "Tip") && tray->icon_png_len == 4 && memcmp(tray->icon_png, "PNG!", 4) == 0;
}
