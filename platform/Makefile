# long-platform for Linux: static library, tests and the C-only demo harness.
#   make                      build $(OUT)/liblng-platform.a
#   make check                unit tests + loop tests + e2e harness (needs xvfb-run, dbus-run-session)
#   make check ASAN=1         same under AddressSanitizer + UBSan, LeakSanitizer with tests/lsan.supp
#   make RELEASE=1            release build: devtools can never be enabled
OUT ?= $(HOME)/long-build/platform$(if $(filter 1,$(ASAN)),-asan)$(if $(filter 1,$(RELEASE)),-release)
PKGS := gtk+-3.0 webkit2gtk-4.1 libsoup-3.0 javascriptcoregtk-4.1
$(shell mkdir -p $(OUT))

CFLAGS ?= -O1 -g
CFLAGS += -std=gnu11 -Wall -Wextra -Werror -Iinclude $(shell pkg-config --cflags $(PKGS))
LIBS := $(shell pkg-config --libs $(PKGS)) -lpthread
ifeq ($(RELEASE),1)
CFLAGS += -DLNG_RELEASE
endif
ifeq ($(ASAN),1)
CFLAGS += -fsanitize=address,undefined -fno-omit-frame-pointer
LDFLAGS += -fsanitize=address,undefined
export ASAN_OPTIONS := detect_leaks=1
export LSAN_OPTIONS := suppressions=$(CURDIR)/tests/lsan.supp:print_suppressions=0
endif

SRC := common/handles.c common/errors.c common/bundle-stub.c linux/app.c linux/crash.c linux/dispatch.c linux/window.c linux/webview.c linux/scheme.c linux/dialog.c linux/menu.c linux/dbusmenu.c linux/tray.c
OBJ := $(SRC:%.c=$(OUT)/%.o)
LIB := $(OUT)/liblng-platform.a
HEADERS := include/lng_platform.h common/common.h linux/internal.h linux/bridge-script.h
GUI = NO_AT_BRIDGE=1 xvfb-run -a dbus-run-session --

all: $(LIB)

$(OUT)/%.o: %.c $(HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

$(LIB): $(OBJ)
	ar rcs $@ $^

$(OUT)/handles-test: tests/c/handles-test.c common/handles.c common/errors.c common/common.h
	$(CC) $(CFLAGS) $(LDFLAGS) $(filter %.c,$^) -lpthread -o $@

$(OUT)/%: tests/c/%.c $(LIB) $(HEADERS)
	$(CC) $(CFLAGS) $(LDFLAGS) $< $(LIB) $(LIBS) -o $@

$(OUT)/harness: tests/e2e/harness.c tests/e2e/harness-checks.c $(LIB) $(HEADERS) tests/e2e/harness.h
	$(CC) $(CFLAGS) $(LDFLAGS) $(filter %.c,$^) $(LIB) $(LIBS) -o $@

$(OUT)/tray-watcher: tests/e2e/tray-watcher.c
	$(CC) $(CFLAGS) $(LDFLAGS) $< $(LIBS) -o $@

check: $(OUT)/handles-test $(OUT)/loop-test $(OUT)/ui-test $(OUT)/tray-watcher $(OUT)/harness
	$(OUT)/handles-test
	$(GUI) $(OUT)/loop-test
	$(GUI) env TRAY_WATCHER=$(OUT)/tray-watcher $(OUT)/ui-test
	$(GUI) $(OUT)/harness

.PHONY: all check
