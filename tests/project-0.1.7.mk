# Builds the apps listed in APPS. Made by `swan init --project`: the swan
# library is swan.c and its headers, so this needs only a C compiler, make,
# pkg-config, libwayland-client and libxkbcommon.
#
#   make             every app, optimised and stripped
#   make NAME        one app
#   make DEBUG=1     debug builds with AddressSanitizer and UBSan
#   make install     copy the apps to BINDIR (~/.local/bin)
#
# Add a new app's name to APPS.

OBJCOPY ?= objcopy
PKG_CONFIG ?= pkg-config
BINDIR ?= $(HOME)/.local/bin

APPS := app

# An app is built from NAME.c, or from NAME_MAIN if set, plus NAME_SOURCES,
# with the pkg-config packages in NAME_PKGS. Keep extra files out of APPS,
# for example in a subfolder:
#   NAME_SOURCES := lib/icons.c
#   NAME_PKGS := libpulse-simple
app_MAIN := main.c

# The swan library: swan.c and its headers, compiled once.
SWAN_CFLAGS := -std=c11 -O2 -g -fPIC -ffunction-sections -fdata-sections -Wall -Wextra
DEPS_CFLAGS := $(shell $(PKG_CONFIG) --cflags wayland-client xkbcommon)
DEPS_LIBS := $(shell $(PKG_CONFIG) --libs wayland-client xkbcommon) -lm -Wl,--gc-sections
SWAN_OBJ := .build/swan.o
SWAN_LIB := $(SWAN_OBJ)

# The apps: optimised and stripped, or with sanitizers when DEBUG is set.
ifdef DEBUG
APP_CFLAGS := -std=c11 -O0 -g -Wall -Wextra -fsanitize=address,undefined -fno-omit-frame-pointer
# Input for screenshots, and warnings about them.
APP_CFLAGS += -Dsw_run=sw_run_shot
else
APP_CFLAGS := -std=c11 -O2 -Wall -Wextra -ffunction-sections -fdata-sections -fno-asynchronous-unwind-tables -s
# Without the tables for tracing a crash, which debug builds need.
SWAN_LIB := .build/swan-release.o
# Compact pointer tables, where glibc (2.36) and the linker have them.
RELR := -Wl,-z,pack-relative-relocs
DEPS_LIBS += $(shell mkdir -p .build; \
	printf '\043include <features.h>\n\043if !__GLIBC_PREREQ(2, 36)\n\043error\n\043endif\nint main(void) { return 0; }\n' | \
	$(CC) $(CFLAGS) $(RELR) -Wl,--fatal-warnings -x c -o .build/relr - $(LDFLAGS) 2>/dev/null && echo '$(RELR)'; rm -f .build/relr)
endif
# Changes when APP_CFLAGS do, so switching DEBUG rebuilds the apps.
APP_FLAGS_FILE := .build/app-flags

all: $(APPS)

$(SWAN_OBJ): swan.c swan.h $(wildcard swan-system.h)
	@mkdir -p $(@D)
	$(CC) $(SWAN_CFLAGS) $(DEPS_CFLAGS) -c -o $@ swan.c

.build/swan-release.o: $(SWAN_OBJ)
	$(OBJCOPY) -g -R .eh_frame -R .rela.eh_frame $< $@

$(APP_FLAGS_FILE): FORCE
	@mkdir -p $(@D)
	@echo '$(APP_CFLAGS)' | cmp -s - $@ || echo '$(APP_CFLAGS)' > $@

pkg_cflags = $(if $($(1)_PKGS),$(shell $(PKG_CONFIG) --cflags $($(1)_PKGS)))
pkg_libs = $(if $($(1)_PKGS),$(shell $(PKG_CONFIG) --libs $($(1)_PKGS)))

# The files in the SW_IMAGE lines of an app, so that it changes with them.
pictures = $(wildcard $(shell sed -n 's/.*SW_IMAGE *([^,]*, *"\([^"]*\)" *).*/\1/p' $(or $($(1)_MAIN),$(1).c) $($(1)_SOURCES) 2>/dev/null))

.SECONDEXPANSION:
$(APPS): %: $$(or $$($$*_MAIN),$$*.c) $$($$*_SOURCES) $$(call pictures,$$*) $(wildcard *.h) $(SWAN_LIB) $(APP_FLAGS_FILE)
	$(CC) $(APP_CFLAGS) $(CFLAGS) $(call pkg_cflags,$*) -o $@ $< $($*_SOURCES) \
		$(SWAN_LIB) $(DEPS_LIBS) $(call pkg_libs,$*) $(LDFLAGS)

install: $(APPS)
	install -d $(BINDIR)
	install -m755 $(APPS) $(BINDIR)

clean:
	rm -f $(SWAN_OBJ) .build/swan-release.o $(APP_FLAGS_FILE) $(APPS)

.PHONY: all install clean FORCE

# Shaders. To add them to this project: swan init --project --gpu
-include swan-gpu/gpu.mk
