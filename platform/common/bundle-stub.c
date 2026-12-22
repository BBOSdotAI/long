// Weak fallback stubs for generated .incbin asset tables (RTv2#2).
// Allows non-bundled targets (like long-test) to link against liblng-platform.a cleanly while
// generated bundle_assets.c provides strong overrides. Always returns a non-NULL pointer.
#include "../include/lng_platform.h"

static const uint8_t EMPTY[1] = {0};

__attribute__((weak)) size_t lng_bundle_asset_count(void) {
    return 0;
}

__attribute__((weak)) const uint8_t *lng_bundle_asset_ptr(size_t index) {
    (void)index;
    return EMPTY;
}

__attribute__((weak)) size_t lng_bundle_asset_len(size_t index) {
    (void)index;
    return 0;
}
