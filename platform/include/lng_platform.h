/* long-platform ABI v0.2: the C layer under the Rattle runtime (docs/abi/long-platform.md).
 * Rattle FFI limits: no unions, no enums (kinds are uint32_t), raw ptr+len pairs never NULL. */
#ifndef LNG_PLATFORM_H
#define LNG_PLATFORM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LNG_ABI_MAJOR 0u
#define LNG_ABI_MINOR 2u

#define LNG_OK 0
#define LNG_E_INVALID (-1)
#define LNG_E_GONE (-2)
#define LNG_E_STOPPED (-3)
#define LNG_E_THREAD (-4)
#define LNG_E_STATE (-5)
#define LNG_E_LIMIT (-6)
#define LNG_E_PLATFORM (-7)

#define LNG_EV_APP_READY 1u
#define LNG_EV_WINDOW_CLOSE_REQUESTED 2u
#define LNG_EV_WINDOW_RESIZED 3u
#define LNG_EV_WINDOW_DESTROYED 4u
#define LNG_EV_WEBVIEW_DESTROYED 5u
#define LNG_EV_IPC_MESSAGE 6u
#define LNG_EV_NAVIGATION_REQUEST 7u
#define LNG_EV_SCHEME_REQUEST 8u
#define LNG_EV_WEBVIEW_COMMITTED 9u
#define LNG_EV_DIALOG_RESULT 10u
#define LNG_EV_MENU_CLICKED 11u
#define LNG_EV_TRAY_ACTIVATE 12u
#define LNG_EV_TRAY_MENU_CLICKED 13u

#define LNG_F_MAIN_FRAME 1u
#define LNG_NAV_OTHER 0u
#define LNG_NAV_LINK 1u
#define LNG_NAV_REDIRECT 2u
#define LNG_NAV_NEW_WINDOW 3u
#define LNG_WINDOW_RESIZABLE 1u
#define LNG_WINDOW_VISIBLE 2u
#define LNG_WEBVIEW_DEVTOOLS 1u
#define LNG_DIALOG_OPEN_FILE 1u
#define LNG_DIALOG_OPEN_FILES 2u
#define LNG_DIALOG_OPEN_FOLDER 3u
#define LNG_DIALOG_SAVE_FILE 4u
#define LNG_MSG_INFO 1u
#define LNG_MSG_WARNING 2u
#define LNG_MSG_ERROR 3u
#define LNG_MSG_CONFIRM 4u
#define LNG_BTN_OK 1u
#define LNG_BTN_OK_CANCEL 2u
#define LNG_BTN_YES_NO 3u
#define LNG_MENU_ITEM 1u
#define LNG_MENU_SUBMENU 2u
#define LNG_MENU_SEPARATOR 3u
#define LNG_MENU_CHECK 4u
#define LNG_MENU_ENABLED 1u
#define LNG_MENU_CHECKED 2u

typedef struct LngEvent {
    uint32_t kind, flags;
    uint64_t handle, id, generation;
    uint32_t width, height, action, reserved;
    const uint8_t *uri;
    size_t uri_len;
    const uint8_t *origin;
    size_t origin_len;
    const uint8_t *method;
    size_t method_len;
    const uint8_t *data;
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
    uint32_t width, height, flags, reserved;
} LngWindowOptions;

typedef struct LngWebviewOptions {
    const uint8_t *url;
    size_t url_len;
    uint32_t flags, reserved;
} LngWebviewOptions;

typedef struct LngFileDialogOptions {
    uint32_t kind, reserved;
    const uint8_t *title;
    size_t title_len;
    const uint8_t *default_path;
    size_t default_path_len;
    const uint8_t *default_name;
    size_t default_name_len;
    const uint8_t *filter_name;
    size_t filter_name_len;
    const uint8_t *filter_patterns;
    size_t filter_patterns_len;
} LngFileDialogOptions;

typedef struct LngMessageDialogOptions {
    uint32_t kind, buttons;
    const uint8_t *title;
    size_t title_len;
    const uint8_t *message;
    size_t message_len;
} LngMessageDialogOptions;

typedef struct LngMenuItem {
    uint32_t id, parent_id, kind, flags;
    const uint8_t *label;
    size_t label_len;
    const uint8_t *accel;
    size_t accel_len;
} LngMenuItem;

typedef struct LngTrayOptions {
    const uint8_t *title;
    size_t title_len;
    const uint8_t *tooltip;
    size_t tooltip_len;
    const uint8_t *icon_png;
    size_t icon_png_len;
} LngTrayOptions;

typedef void (*LngEventFn)(const LngEvent *event, void *user);
typedef void (*LngTaskFn)(void *user, uint32_t cancelled);

uint32_t lng_abi_version(void);
size_t lng_last_error(uint8_t *buf, size_t buf_len);

int32_t lng_init(void);
int32_t lng_set_event_handler(LngEventFn handler, void *user);
int32_t lng_set_limits(uint64_t max_ipc_body, uint32_t max_pending_requests);
int32_t lng_run(void);
int32_t lng_quit(void);
int32_t lng_post_to_main(LngTaskFn task, void *user);
int32_t lng_shutdown(void);

int32_t lng_window_create(const LngWindowOptions *options, uint64_t *out_window);
int32_t lng_window_set_title(uint64_t window, const uint8_t *title, size_t title_len);
int32_t lng_window_set_size(uint64_t window, uint32_t width, uint32_t height);
int32_t lng_window_set_visible(uint64_t window, uint32_t visible);
int32_t lng_window_destroy(uint64_t window);
int32_t lng_window_set_menu(uint64_t window, const LngMenuItem *items, size_t count);

int32_t lng_webview_create(uint64_t window, const LngWebviewOptions *options, uint64_t *out_webview);
int32_t lng_webview_navigate(uint64_t webview, const uint8_t *url, size_t url_len);
int32_t lng_webview_post_message(uint64_t webview, uint64_t generation, const uint8_t *message, size_t message_len);
int32_t lng_navigation_decide(uint64_t decision, uint32_t allow);
int32_t lng_scheme_respond(uint64_t request, uint32_t status, const uint8_t *mime, size_t mime_len,
                           const LngHeader *headers, size_t header_count, const uint8_t *body, size_t body_len);

int32_t lng_dialog_file(uint64_t parent_window, const LngFileDialogOptions *options, uint64_t *out_id);
int32_t lng_dialog_message(uint64_t parent_window, const LngMessageDialogOptions *options, uint64_t *out_id);
int32_t lng_tray_set(const LngTrayOptions *options, const LngMenuItem *menu, size_t menu_count);
int32_t lng_tray_clear(void);

size_t lng_bundle_asset_count(void);
const uint8_t *lng_bundle_asset_ptr(size_t index);
size_t lng_bundle_asset_len(size_t index);

#ifdef __cplusplus
}
#endif

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L && UINTPTR_MAX == UINT64_MAX
_Static_assert(sizeof(LngEvent) == 112 && offsetof(LngEvent, data_len) == 104, "LngEvent layout");
_Static_assert(sizeof(LngHeader) == 32 && sizeof(LngWindowOptions) == 32 && sizeof(LngWebviewOptions) == 24, "v0.1 sizes");
_Static_assert(sizeof(LngFileDialogOptions) == 88 && sizeof(LngMessageDialogOptions) == 40, "dialog sizes");
_Static_assert(sizeof(LngMenuItem) == 48 && sizeof(LngTrayOptions) == 48, "menu/tray sizes");
#endif

#endif
