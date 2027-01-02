# swan: build the library, the tests, the release layout, and the library/app boundary check.
# The examples are swan projects of their own, built by the swan command (`make examples`).
CC ?= cc
LD ?= ld
AR ?= ar
OBJCOPY ?= objcopy
NM ?= nm
PKG_CONFIG ?= pkg-config
WAYLAND_SCANNER ?= wayland-scanner
CLANG_FORMAT ?= clang-format

PYTHON ?= python3

# `make release` reruns make with BUILD and OPT changed; see below.
BUILD ?= .build
GEN := $(BUILD)/generated
OBJ := $(BUILD)/obj
TEST_BIN := $(BUILD)/tests

OPT ?= -O2 -g
CFLAGS += $(OPT) -std=c11 -Wall -Wextra -Wpedantic -Werror
WAYLAND_CFLAGS := $(shell $(PKG_CONFIG) --cflags wayland-client xkbcommon)
WAYLAND_LIBS := $(shell $(PKG_CONFIG) --libs wayland-client xkbcommon)
PROTOCOLS_DIR := $(shell $(PKG_CONFIG) --variable=pkgdatadir wayland-protocols)

# Cursor-shape refers to the tablet-tool interface, so its glue is needed too.
PROTOCOLS := xdg-shell xdg-decoration-unstable-v1 viewporter fractional-scale-v1 cursor-shape-v1 tablet-unstable-v2 \
	ext-workspace-v1 wlr-foreign-toplevel-management-unstable-v1 wlr-layer-shell-unstable-v1
xdg-decoration-unstable-v1_XML := $(PROTOCOLS_DIR)/unstable/xdg-decoration/xdg-decoration-unstable-v1.xml
viewporter_XML := $(PROTOCOLS_DIR)/stable/viewporter/viewporter.xml
tablet-unstable-v2_XML := $(PROTOCOLS_DIR)/unstable/tablet/tablet-unstable-v2.xml
# These are in the repository, as few distributions have them all. Ubuntu 22.04, where releases are
# compiled, lacks the second and third, and has an older xdg-shell.
xdg-shell_XML := third_party/wayland/xdg-shell.xml
fractional-scale-v1_XML := third_party/wayland/fractional-scale-v1.xml
cursor-shape-v1_XML := third_party/wayland/cursor-shape-v1.xml
ext-workspace-v1_XML := third_party/wayland/ext-workspace-v1.xml
wlr-foreign-toplevel-management-unstable-v1_XML := third_party/wayland/wlr-foreign-toplevel-management-unstable-v1.xml
wlr-layer-shell-unstable-v1_XML := third_party/wayland/wlr-layer-shell-unstable-v1.xml
# The core protocol too: wayland-client.h as the system has it, but with the requests and events
# in our wayland.xml. What can't be newer than the system is libwayland itself: see wl_compositor in swan.c.
wayland_XML := third_party/wayland/wayland.xml
PROTOCOL_HEADERS := $(PROTOCOLS:%=$(GEN)/%-client-protocol.h) $(GEN)/wayland-client-protocol.h $(GEN)/wayland-client.h
PROTOCOL_OBJECTS := $(PROTOCOLS:%=$(OBJ)/%-protocol.o)

LIB := $(BUILD)/libswan.a
SOURCES := src/core/channel.c src/core/channel-io.c src/core/swan.c src/core/dock.c src/core/io.c src/core/work.c src/core/task.c src/core/task-thread.c src/core/keep.c src/core/surface.c src/core/img.c src/core/picture.c src/core/svg.c src/core/desktop.c src/core/shot.c src/core/shot-controls.c src/core/clipboard.c src/core/compose.c src/core/ui.c src/core/edit.c src/core/layout.c src/core/themes.c src/core/palette.c src/core/system-theme.c src/core/canvas.c src/core/path.c src/core/tiny-font.c
# The part of liburing that src/core/io.c uses, compiled in (third_party/liburing).
URING := third_party/liburing
URING_SOURCES := $(URING)/setup.c $(URING)/queue.c $(URING)/register.c
URING_HEADERS := $(shell find $(URING) -name '*.h')
URING_OBJECTS := $(URING_SOURCES:$(URING)/%.c=$(OBJ)/uring-%.o)
URING_CFLAGS := -isystem $(URING)/include
COMPONENT_HEADERS := $(wildcard src/components/*.h)
COMPONENTS := $(wildcard src/components/*.c)
SYSTEM_SOURCES := $(wildcard src/system/*.c)
SYSTEM_OBJECTS := $(SYSTEM_SOURCES:src/system/%.c=$(OBJ)/system-%.o)
PUBLIC_HEADERS := include/swan.h include/swan-icons.h
# What only the host of swan run --watch calls.
HOST_HEADER := include/swan-host.h
STB := third_party/stb
HEADERS := include/swan.h $(HOST_HEADER) $(wildcard src/core/*.h) $(COMPONENT_HEADERS) $(URING_HEADERS) $(STB)/stb_image.h
SYSTEM_HEADERS := include/swan.h $(wildcard src/system/*.h)
FONT_SOURCE := $(GEN)/font-default.c
LIB_OBJECTS := $(SOURCES:src/core/%.c=$(OBJ)/%.o) $(COMPONENTS:src/components/%.c=$(OBJ)/component-%.o) \
	$(OBJ)/font-default.o $(PROTOCOL_OBJECTS) $(URING_OBJECTS)
# One section per function and variable, so an app's --gc-sections drops whatever
# it never calls, components included.
$(LIB_OBJECTS) $(SYSTEM_OBJECTS): CFLAGS += -ffunction-sections -fdata-sections
# Keep the installed CLI templates independent of the checkout galleries.
CLI_EXAMPLES := blink battery cpu monitor dashboard search form list
EXAMPLES := $(CLI_EXAMPLES) counter find length copy pipe reader worker metronome cards departures swatches packing controls components player bar pictures
SHOWCASE := dashboard processes daw editor glow fractal nebula sparks shaders swan swan-monitor swan-themes
SWAN_CLI := cli/swan
# cli/build.sh compiles these, for cli/swan, make install and make package.
CLI_SOURCES := $(wildcard cli/*.c)
CLI_CFLAGS := -std=c11 -O2 -Wall -Wextra -Wpedantic $(URING_CFLAGS)

# Tests run with AddressSanitizer and UBSan; TEST_SANITIZE= turns them off.
TEST_SANITIZE ?= -fsanitize=address,undefined -fno-omit-frame-pointer

.PHONY: all test-shaders test-presentation examples examples-release showcase gallery check check-gc dist release-dist dist-files install uninstall package print-version FORCE \
	test golden compile-commands format format-check clean
.SECONDARY:
all: $(LIB) compile-commands

$(GEN) $(OBJ) $(TEST_BIN):
	mkdir -p $@

$(GEN)/%-client-protocol.h: | $(GEN)
	$(WAYLAND_SCANNER) client-header $($*_XML) $@
$(GEN)/wayland-client.h: Makefile | $(GEN)
	@printf '#ifndef WAYLAND_CLIENT_H\n#define WAYLAND_CLIENT_H\n#include "wayland-client-core.h"\n#include "wayland-client-protocol.h"\n#endif\n' > $@
$(GEN)/%-protocol.c: | $(GEN)
	$(WAYLAND_SCANNER) private-code $($*_XML) $@

$(OBJ)/%-protocol.o: $(GEN)/%-protocol.c | $(OBJ)
	$(CC) $(CFLAGS) $(WAYLAND_CFLAGS) -c -o $@ $<

# GCC's default -O2 skips the full-frame clear with a runtime pixel count.
$(OBJ)/canvas.o: private CFLAGS += -ftree-vectorize
$(OBJ)/canvas.o: Makefile

$(OBJ)/%.o: src/core/%.c $(HEADERS) $(PROTOCOL_HEADERS) | $(OBJ)
	$(CC) $(CFLAGS) -Iinclude -Isrc/core -I$(GEN) -I$(STB) $(URING_CFLAGS) $(WAYLAND_CFLAGS) -c -o $@ $<

# Vendored code, so its warnings aren't ours to fix.
$(OBJ)/uring-%.o: $(URING)/%.c $(URING_HEADERS) | $(OBJ)
	$(CC) $(CFLAGS) -w -D_GNU_SOURCE -I$(URING) -I$(URING)/include -c -o $@ $<

# Shipped components see only include/, like an app, so they can only use
# what an app could.
$(OBJ)/component-%.o: src/components/%.c include/swan.h $(COMPONENT_HEADERS) | $(OBJ)
	$(CC) $(CFLAGS) -Iinclude -c -o $@ $<

# The built-in font: fonts/default.tvf (a subset of JetBrains Mono Nerd Font,
# made by mib's tools/subset-font.py) compiled in as C data. An app-chosen font
# would come through the same tiny_font_open(data, size) call.
$(FONT_SOURCE): fonts/default.tvf tools/embed-font.py | $(GEN)
	$(PYTHON) tools/embed-font.py $< $@ font_default
$(OBJ)/font-default.o: $(FONT_SOURCE) | $(OBJ)
	$(CC) $(CFLAGS) -c -o $@ $<

# Each Linux reader is a separate archive member, even without linker GC.
$(OBJ)/system-%.o: src/system/%.c $(SYSTEM_HEADERS) | $(OBJ)
	$(CC) $(CFLAGS) -Iinclude -c -o $@ $<

# A plain channel can link on its own without Wayland or the event loop.
# The UI is one relocatable object with every symbol except public sw_*
# (excluding internal sw__*) made local, so apps can only reach what the public headers declare.
# --unique keeps each file's copy of a static, such as sw_s, a section of its own:
# merged, using one component would link every component's copy.
$(LIB): $(LIB_OBJECTS) $(SYSTEM_OBJECTS)
	$(LD) -r --unique -o $(OBJ)/libswan.o $(filter-out $(OBJ)/channel.o,$(LIB_OBJECTS))
	$(OBJCOPY) -w --keep-global-symbol='sw_[!_]*' $(OBJ)/libswan.o
	rm -f $@
	$(AR) rcs $@ $(OBJ)/libswan.o $(OBJ)/channel.o $(SYSTEM_OBJECTS)

# The library that apps get, lib/swan.o: one object, which the swan command and a
# project's Makefile link with --gc-sections. An object and not an archive, as the host
# for --watch has to have all of it. There are two ways to make it.
#
# For an installed swan, src/swan-all.c compiles everything as one: that takes longer,
# and apps are smaller. The functions in the public headers are marked there, so that
# the rest can go. -g1 is enough for a crash to name the line, as in swan/core/ui.c:12,
# which is src/core/ui.c. -fwhole-program is GCC's. Clang doesn't know it, and its
# library is larger, so objcopy hides the internal names, which GCC has dropped already.
WHOLE := $(BUILD)/whole/swan.o
SINGLE_O := $(BUILD)/single/swan.o
WHOLE_CFLAGS := -std=c11 -O2 -g1 -fno-ident -fPIC -ffunction-sections -fdata-sections -Wall -Wextra -Wpedantic -Werror \
	-ffile-prefix-map=src/=swan/ -ffile-prefix-map=$(GEN)/=swan/generated/ -ffile-prefix-map=third_party/=swan/third_party/ \
	-ffile-prefix-map=$(CURDIR)=.
WHOLE_SOURCES := $(PROTOCOLS:%=$(GEN)/%-protocol.c) $(FONT_SOURCE) $(SOURCES) $(COMPONENTS) $(SYSTEM_SOURCES) $(URING_SOURCES)
# The public functions, one on a line. In the library's C dialect: C11 expands bool to _Bool.
$(GEN)/public.txt: $(PUBLIC_HEADERS) $(HOST_HEADER) | $(GEN)
	@$(CC) -std=c11 -E -P -x c $(PUBLIC_HEADERS) $(HOST_HEADER) | \
		grep -v '^static' | grep -E '^[a-zA-Z_][a-zA-Z0-9_ *]*\bsw_[a-z0-9_]+\(' | \
		grep -oE 'sw_[a-z0-9_]+\(' | tr -d '(' | LC_ALL=C sort -u > $@.tmp
	@mv $@.tmp $@
$(GEN)/swan-public.h: $(GEN)/public.txt
	@{ printf '#include "%s"\n' $(notdir $(PUBLIC_HEADERS) $(HOST_HEADER)); \
		printf '#ifndef __clang__\n'; \
		sed 's/.*/extern __typeof__(&) & __attribute__((externally_visible));/' $<; \
		printf '#endif\n'; } > $@
$(WHOLE): src/swan-all.c $(GEN)/swan-public.h $(WHOLE_SOURCES) $(HEADERS) $(SYSTEM_HEADERS) $(PROTOCOL_HEADERS) Makefile
	@mkdir -p $(@D)
	$(CC) $(WHOLE_CFLAGS) $$($(CC) --version | grep -q clang || echo -fwhole-program) \
		-Iinclude -Isrc/core -I$(GEN) -I$(STB) -I$(URING) $(URING_CFLAGS) $(WAYLAND_CFLAGS) -c -o $@.tmp $<
	$(OBJCOPY) -w --keep-global-symbol='sw_[!_]*' $@.tmp
	mv $@.tmp $@

# For a linked checkout it is joined from the objects here, which is faster while working
# on swan. Apps are 13 to 20 KB larger with it.
PARTS := $(BUILD)/parts.o
$(PARTS): $(LIB_OBJECTS) $(SYSTEM_OBJECTS)
	$(LD) -r --unique -o $@.tmp $^
	$(OBJCOPY) -w --keep-global-symbol='sw_[!_]*' $@.tmp
	mv $@.tmp $@

# examples/ is a swan project, one UI per .c file, linked to this checkout by
# the relative path in its .swan-local. So the examples build the way any app
# does: the swan command, against .build/dist. Binaries land next to their
# sources (examples/blink), optimised and stripped with examples-release.
examples:
	@cd examples && $(CURDIR)/$(SWAN_CLI) build --debug
examples-release:
	@cd examples && $(CURDIR)/$(SWAN_CLI) build

# These need slangc and a working Vulkan device, unlike the CPU test suite, and
# test-presentation needs sway too. Try make -j4 test-presentation.
SHADER_TESTS := cli-shaders cli-project-shaders
WAYLAND_TESTS := wayland-shaders wayland-layers wayland-pointer wayland-fps wayland-themes wayland-keep wayland-tasks wayland-compose wayland-desktop wayland-copy wayland-transparent wayland-dock wayland-max-size wayland-img
.PHONY: $(SHADER_TESTS) $(WAYLAND_TESTS) test-volume
test-shaders: $(SHADER_TESTS)
test-presentation: $(WAYLAND_TESTS)
$(SHADER_TESTS): dist
	@sh tests/$@.sh
$(WAYLAND_TESTS): dist
	@timeout 60 sh tests/$@.sh

test-volume:
	@timeout 60 sh tests/volume.sh

# Keep the audio and shader tools optional for the rest of the checkout.
showcase:
	@set -e; cd showcase; for app in $(SHOWCASE); do \
		if grep -q SW_SHADER "$$app.c" && ! grep -q 'swan-shaders: optional' "$$app.c" && ! (command -v slangc >/dev/null && $(PKG_CONFIG) --exists vulkan); then \
			echo "skipping $$app (Slang or Vulkan unavailable)"; continue; \
		fi; \
		if [ "$$app" = daw ] && ! $(PKG_CONFIG) --exists libpulse-simple; then \
			echo "skipping daw (libpulse-simple unavailable)"; continue; \
		fi; \
		$(CURDIR)/$(SWAN_CLI) build --debug "$$app"; \
	done

# The book, as GitHub builds it: with no fonts but Typst's own and those in docs/.
.PHONY: book
book:
	@mkdir -p $(BUILD)
	typst compile --root . --font-path docs/fonts --ignore-system-fonts docs/book.typ $(BUILD)/book.pdf

# Only deterministic frames, in no home folder that has a theme. Never publish a screenshot of the local process list.
gallery:
	@mkdir -p $(BUILD)/gallery docs/gallery
	@set -e; unset SWAN_THEME SWAN_SHOT_SCALE SWAN_SHOT_TICKS SWAN_SHOT_SIZE SWAN_SHOT_INPUT XDG_STATE_HOME; \
	export HOME=$(abspath $(BUILD))/gallery; \
	for src in examples/departures examples/swatches examples/packing showcase/daw showcase/editor showcase/swan-themes; do \
		name=$${src##*/}; png=$(abspath $(BUILD))/gallery/$$name.png; \
		if [ "$$name" = editor ]; then \
			(cd showcase && $(CURDIR)/$(SWAN_CLI) build editor && HOME=$(CURDIR) SWAN_SHOT="$$png" ./editor ../cli/templates/starter.c); \
			magick "$$png" -strip "docs/gallery/$$name.png"; continue; \
		fi; \
		state=; \
		if [ "$$name" = swan-themes ]; then state="--key end --key up --key left --wait 0.7 --scale 2"; fi; \
		(cd "$${src%/*}" && $(CURDIR)/$(SWAN_CLI) agent shot "$$name" $$state -o "$$png"); \
		magick "$$png" -strip "docs/gallery/$$name.png"; \
	done; \
	$(PYTHON) tools/themes-gif.py $(SWAN_CLI) $(BUILD)/gallery

# One version of swan as it's installed: the headers, the library, the starters, the
# examples, VERSION, and src/, which is only there to read: nothing compiles it. The
# headers, the library and src/ are read-only, so that nobody changes them by accident.
# A linked checkout uses .build/dist/, and make install and make package copy
# .build/release-dist/. They differ only in how lib/swan.o is made: see above.
# The version comes from the newest vMAJOR.MINOR.PATCH tag, so tagging a commit is
# the whole release step. Override it with make SWAN_VERSION=1.2.3; without git
# or tags it is 0.0.0.
ifndef SWAN_VERSION
SWAN_VERSION := $(or $(patsubst v%,%,$(shell git describe --tags --abbrev=0 --match 'v[0-9]*.[0-9]*.[0-9]*' 2>/dev/null)),0.0.0)
endif
DIST_OPT := -O2 -g -fPIC -ffunction-sections -fdata-sections
RELEASE_DIST := $(BUILD)/release-dist
DIST ?= $(BUILD)/dist
RELEASE_GUIDES := $(RELEASE_DIST)/templates/agents-folder.md $(RELEASE_DIST)/templates/agents-project.md
AGENTS_GUIDES := $(DIST)/templates/agents-folder.md $(DIST)/templates/agents-project.md
DIST_FILES := $(DIST)/lib/swan.o $(DIST)/swan.h $(DIST)/swan-system.h $(DIST)/swan-icons.h $(DIST)/swan.c \
	$(patsubst %,$(DIST)/%,$(shell find src -name '*.[ch]')) \
	$(DIST)/templates/gpu.mk $(DIST)/templates/shaders.py $(DIST)/templates/colors.slang \
	$(DIST)/templates/shader-runtime.c $(DIST)/templates/shader-runtime.h $(DIST)/templates/shader-present.h \
	$(DIST)/templates/starter.c $(DIST)/templates/hot-host.c $(DIST)/templates/swan-host.h $(DIST)/templates/clang-format $(AGENTS_GUIDES) \
	$(CLI_EXAMPLES:%=$(DIST)/examples/%.c) \
	$(DIST)/licenses/LICENSE $(DIST)/licenses/OFL.txt $(DIST)/licenses/NERD-FONTS-LICENSE.txt \
	$(DIST)/licenses/THEMES-LICENSES.txt $(DIST)/licenses/LUCIDE-LICENSE.txt \
	$(DIST)/licenses/LIBURING-LICENSE.txt $(DIST)/licenses/STB-LICENSE.txt \
	$(DIST)/VERSION
dist:
	@$(MAKE) --no-print-directory BUILD=$(BUILD)/dist-build DIST=$(DIST) OPT="$(DIST_OPT)" DIST_LIBRARY=$(BUILD)/dist-build/parts.o dist-files
release-dist:
	@$(MAKE) --no-print-directory DIST=$(RELEASE_DIST) DIST_LIBRARY=$(WHOLE) dist-files
dist-files: $(DIST_FILES)
	@# Drop files that are no longer part of it, so install never ships them.
	@find $(DIST) -type f | while read -r f; do \
		case " $(DIST_FILES) " in *" $$f "*) ;; *) rm -f "$$f" ;; esac; \
	done; find $(DIST) -type d -empty -delete

$(DIST)/lib/swan.o: $(DIST_LIBRARY)
	install -Dm444 $< $@
$(DIST)/%.h: include/%.h
	install -Dm444 $< $@
$(DIST)/src/%: src/%
	@install -Dm444 $< $@
$(DIST)/templates/swan-host.h: $(HOST_HEADER)
	install -Dm444 $< $@

# The library as one file for a project of its own, which swan init --project copies, with
# the Wayland protocol code, the font and the licences in it. From src/swan-all.c too.
SWAN_LICENSES := LICENSE fonts/OFL.txt fonts/NERD-FONTS-LICENSE.txt third_party/themes/THEMES-LICENSES.txt $(URING)/LICENSE $(STB)/LICENSE
$(DIST)/swan.c: tools/amalgamate.py src/swan-all.c $(WHOLE_SOURCES) $(HEADERS) $(SYSTEM_HEADERS) $(PROTOCOL_HEADERS) \
		$(LIB_OBJECTS) $(SYSTEM_OBJECTS) $(SWAN_LICENSES) $(DIST)/VERSION
	@mkdir -p $(@D)
	$(PYTHON) tools/amalgamate.py $@.tmp $(SWAN_VERSION) "$$(sed -n 's/^commit=//p' $(DIST)/VERSION)" src/swan-all.c \
		--include include src/core src/system src/components $(GEN) $(STB) $(URING) $(URING)/include \
		--hide $(LIB_OBJECTS) $(SYSTEM_OBJECTS) --license $(SWAN_LICENSES)
	@chmod 444 $@.tmp
	mv -f $@.tmp $@

# The AGENTS.md swan init gives app folders: one for a swan folder, one for
# a --project, from one template, with the font's characters filled in.
$(DIST)/templates/agents-%.md: cli/templates/AGENTS.md fonts/default.json tools/agents-guide.py
	@mkdir -p $(@D)
	$(PYTHON) tools/agents-guide.py $* cli/templates/AGENTS.md fonts/default.json $@
$(DIST)/templates/clang-format: .clang-format
	install -Dm644 $< $@
$(DIST)/templates/%: cli/templates/%
	install -Dm644 $< $@
$(DIST)/examples/%: examples/%
	install -Dm644 $< $@
$(DIST)/licenses/LICENSE: LICENSE
	install -Dm644 $< $@
$(DIST)/licenses/THEMES-LICENSES.txt: third_party/themes/THEMES-LICENSES.txt
	install -Dm644 $< $@
$(DIST)/licenses/LUCIDE-LICENSE.txt: third_party/lucide/LICENSE
	install -Dm644 $< $@
$(DIST)/licenses/LIBURING-LICENSE.txt: $(URING)/LICENSE
	install -Dm644 $< $@
$(DIST)/licenses/STB-LICENSE.txt: $(STB)/LICENSE
	install -Dm644 $< $@
$(DIST)/licenses/%: fonts/%
	install -Dm644 $< $@
# glibc= is what the library was compiled with, for the message when it doesn't fit.
# Rewritten only when its contents change, so an unchanged dist stays a no-op.
# Its own temporary file, as two swan builds may run this at once.
$(DIST)/VERSION: FORCE
	@mkdir -p $(@D) $(BUILD); tmp=$(BUILD)/VERSION.$$$$; \
	printf 'version=%s\ncommit=%s\nglibc=%s\n' '$(SWAN_VERSION)' \
		"$$(git describe --always --dirty 2>/dev/null || echo unknown)" \
		"$$(printf '%s\n' '#include <limits.h>' '__GLIBC__.__GLIBC_MINOR__' | $(CC) -E -P -x c - | tail -n1 | tr -d ' ')" > $$tmp; \
	if cmp -s $$tmp $@; then rm $$tmp; else mv $$tmp $@; fi
FORCE:

# make install: the swan command and this version of swan. Run as a normal
# user it installs into ~/.local (no sudo), and as root into /usr/local.
# Packagers set PREFIX and DESTDIR, e.g. make install PREFIX=/usr DESTDIR="$pkgdir".
# Installing replaces the version in the same MAJOR.MINOR series (0.1.2 replaces
# 0.1.1); a new series (0.2.0, 1.3.0) is
# added next to the others, so projects pinned to an older one keep building.
DEFAULT_PREFIX := $(if $(filter 0,$(shell id -u)),/usr/local,$(HOME)/.local)
PREFIX ?= $(DEFAULT_PREFIX)
BINDIR ?= $(PREFIX)/bin
# ~/.local/share, or $XDG_DATA_HOME if it's set, where the swan command looks first.
DATADIR ?= $(if $(and $(XDG_DATA_HOME),$(filter $(HOME)/.local,$(PREFIX))),$(XDG_DATA_HOME),$(PREFIX)/share)
SWAN_DATA = $(DESTDIR)$(DATADIR)/swan
SWAN_CACHE = $${XDG_CACHE_HOME:-$$HOME/.cache}/swan
SWAN_SERIES := $(word 1,$(subst ., ,$(SWAN_VERSION))).$(word 2,$(subst ., ,$(SWAN_VERSION)))

# The swan command used to compile the library into the cache, and no longer does, so
# what it left there goes.
install: release-dist
	@set -e; dest='$(SWAN_DATA)/$(SWAN_SERIES)'; \
	rm -rf "$$dest.new"; mkdir -p "$$dest.new"; \
	cp -R $(RELEASE_DIST)/. "$$dest.new"; \
	for old in '$(SWAN_DATA)/$(SWAN_SERIES)' '$(SWAN_DATA)'/$(SWAN_SERIES).*; do \
		case $$old in *.new) continue ;; esac; \
		[ -d "$$old" ] || continue; \
		[ "$$old" = "$$dest" ] || echo "replacing swan $${old##*/}"; \
		rm -rf "$$old"; \
	done; \
	mv "$$dest.new" "$$dest"; \
	if [ -z '$(DESTDIR)' ]; then rm -rf "$(SWAN_CACHE)"/[0-9]*.[0-9]* "$(SWAN_CACHE)"/watch/swan-*.o; fi; \
	CC='$(CC)' sh cli/build.sh '$(BUILD)/swan-cli' $(SWAN_VERSION); \
	install -Dm755 '$(BUILD)/swan-cli' '$(DESTDIR)$(BINDIR)/swan'; \
	echo "installed swan $(SWAN_VERSION): $(DESTDIR)$(BINDIR)/swan and $$dest"; \
	others=$$(cd '$(SWAN_DATA)' && ls -d */ 2>/dev/null | tr -d / | grep -vxF '$(SWAN_SERIES)' | tr '\n' ' '); \
	[ -z "$$others" ] || echo "also installed: $$others(make uninstall removes every version)"
	@if [ -z '$(DESTDIR)' ]; then \
		'$(BINDIR)/swan' _prepare '$(SWAN_DATA)/$(SWAN_SERIES)' || true; fi
	@if [ -z '$(DESTDIR)' ]; then case ":$$PATH:" in *':$(BINDIR):'*) ;; *) \
		echo "warning: $(BINDIR) isn't on your PATH. Add it in your shell's config, e.g.:"; \
		echo '  export PATH="$(BINDIR):$$PATH"' ;; esac; fi

# Removes the swan command, every installed version and the cache.
uninstall:
	rm -f '$(DESTDIR)$(BINDIR)/swan'
	rm -rf '$(SWAN_DATA)'
	@if [ -z '$(DESTDIR)' ]; then rm -rf "$(SWAN_CACHE)"; fi

# The release archive for this kind of processor, for install.sh: .build/release/.
package:
	SWAN_VERSION=$(SWAN_VERSION) sh tools/package-release.sh

# The version a build here gets, for scripts.
print-version:
	@echo $(SWAN_VERSION)

# The library as users get it: it must compile warning-free with -Werror, have every
# source, export only what the public headers declare, and let apps drop the components
# they don't use.
check-gc: release-dist $(WHOLE) $(GEN)/public.txt
	@printf '%s\n' $(notdir $(PROTOCOLS:%=%-protocol.c) $(FONT_SOURCE)) $$(find src -name '*.c' ! -name swan-all.c | sed 's,^src/,,') \
		$(URING_SOURCES:%=../%) | LC_ALL=C sort > $(BUILD)/sources.txt
	@if ! sed -n 's/^#include "\(.*\.c\)"$$/\1/p' src/swan-all.c | LC_ALL=C sort | diff -u $(BUILD)/sources.txt -; then \
		echo "check: src/swan-all.c doesn't have all of swan's sources once (- missing, + not a source or there twice)"; \
		exit 1; \
	fi
	@echo "check: src/swan-all.c has every source"
	@$(NM) -g --defined-only $(WHOLE) | awk 'NF == 3 { print $$3 }' | LC_ALL=C sort > $(BUILD)/exported-whole.txt
	@if ! diff -u $(GEN)/public.txt $(BUILD)/exported-whole.txt; then \
		echo "check: swan.o exports differ from public headers (- declared only, + exported only)"; \
		exit 1; \
	fi
	@echo "check: swan.o compiles with -Werror and exports only what the public headers declare"
	@# swan.c, for projects of their own: with a plain command, and as their Makefile does.
	@mkdir -p $(BUILD)/single
	@$(CC) -O2 -Wall -Wextra -Werror -c -o $(BUILD)/single/plain.o $(RELEASE_DIST)/swan.c
	@$(CC) -std=c11 -O2 -g -fPIC -ffunction-sections -fdata-sections -Wall -Wextra -Wpedantic -Werror -c -o $(SINGLE_O) $(RELEASE_DIST)/swan.c
	@$(NM) -g --defined-only $(BUILD)/single/plain.o | awk 'NF == 3 { print $$3 }' | LC_ALL=C sort > $(BUILD)/single/exported.txt
	@if ! diff -u $(GEN)/public.txt $(BUILD)/single/exported.txt; then \
		echo "check: swan.c exports differ from public headers (- declared only, + exported only)"; \
		exit 1; \
	fi
	@echo "check: swan.c compiles without special flags and exports only what the public headers declare"
	@# The app guides may only name what the public headers have.
	@missing=$$(cat $(RELEASE_GUIDES) | grep -oE '\b(sw|swan|SW|SWAN)_[A-Za-z0-9_]+' | grep -v '_$$' | sort -u | \
		while read -r n; do grep -qw "$$n" $(PUBLIC_HEADERS) || echo "$$n"; done); \
	if [ -n "$$missing" ]; then echo "check: AGENTS.md names what the public headers lack:" $$missing; exit 1; fi
	@{ echo '#include "swan.h"'; echo 'int main(void) {'; \
		cat $(RELEASE_GUIDES) | grep -oE '\bsw_[sc]\.[a-z0-9_.]*[a-z0-9_]' | sort -u | sed 's/.*/(void)&;/'; \
		echo '}'; } | $(CC) -std=c11 -fsyntax-only -Iinclude -x c - || \
		{ echo "check: AGENTS.md names styles or colours that swan.h lacks"; exit 1; }
	@echo "check: the AGENTS.md guides name only what the public headers have"
	@$(PYTHON) tests/field-guide.py docs/field-guide.typ > $(BUILD)/field-guide.c
	@$(CC) -std=c11 -Wall -Wextra -Werror -Wno-unused -fsyntax-only -Iinclude $(BUILD)/field-guide.c
	@echo "check: the code in the book's field guide compiles"
	@$(PYTHON) tests/reference.py docs/reference.typ include/swan.h > $(BUILD)/reference.c
	@$(CC) -std=c11 -Wall -Wextra -Werror -Wno-unused -fsyntax-only -Iinclude $(BUILD)/reference.c
	@echo "check: the book's API reference has all that the public headers have"
	@$(PYTHON) tests/header-docs.py $(SWAN_CLI) $(PUBLIC_HEADERS)
	@echo "check: swan agent docs has all that the public headers have"
	@# See io.h. The two of stb_image are only for apps with pictures, or that set the brightness.
	@found=$$(objdump -r -j .data.rel.ro.local $(WHOLE) 2>/dev/null | \
		awk '$$3 ~ /^\.text\./ && $$3 !~ /^\.text\.stbi_/ {print $$3}' | paste -sd ' ' -); \
	if [ -n "$$found" ]; then \
		echo "check: the compiler put these in one table, so apps link all or none: $$found"; exit 1; \
	fi
	@set -e; for e in blink battery monitor waveform; do \
		source=examples/$$e.c; expected=; \
		case $$e in \
			battery) expected="sw_sys_read_battery" ;; \
			monitor) expected="sw_graph_with sw_sys_read_cpu sw_sys_read_memory" ;; \
			waveform) source=tests/gc-waveform.c; expected=sw_waveform_with ;; \
		esac; \
		$(CC) -std=c11 -O2 -Iinclude -o $(BUILD)/gc-$$e $$source $(WHOLE) \
			$(WAYLAND_LIBS) -lm -Wl,--gc-sections; \
		found=$$($(NM) --defined-only $(BUILD)/gc-$$e | \
			awk '$$3 ~ /^(children_update|sw_(graph_with|waveform_with)|sw_sys_.*|(sw_)?keep_.*|desk_.*|(sw_)?dock_.*|act|act_.*|sw_shot_.*|ui_items|ui_note|ui_report_overflow|ui_find_text|sw__shot_tools|(sw_)?task_.*|forget_task|sw_channel_.*|channel_.*|sw_io_work|(sw_)?work_.*|(sw_)?img_.*|picture_.*|stbi_.*)$$/ {print $$3}' | sort | paste -sd ' ' -); \
		if [ "$$found" != "$$expected" ]; then \
			echo "check: $$e linked [$$found], expected [$$expected]"; exit 1; \
		fi; \
	done
	@for t in starter; do $(CC) -std=c11 -Wall -Wextra -Werror -Iinclude \
		-o $(BUILD)/gc-template-$$t cli/templates/$$t.c $(WHOLE) $(WAYLAND_LIBS) -lm \
		|| exit 1; done
	@echo "check: apps link only the readers and components they use"

# One reader with a connection, so all of its functions are in one archive member.
VOLUME_FNS := sw_sys_open_volume sw_sys_read_volume sw_sys_set_muted sw_sys_set_volume

# Exported symbols must be exactly the functions swan.h declares.
check: $(LIB) check-gc
	@$(CC) -std=c11 -Iinclude -o $(BUILD)/gc-channel tests/channel-test.c $(LIB) -pthread
	@echo "check: a plain channel links without the UI"
	@for f in $(CLI_SOURCES); do $(CC) $(CLI_CFLAGS) -Werror -c -o $(BUILD)/cli-check.o $$f || exit 1; done
	@echo "check: the swan command compiles with -Werror"
	@set -e; for fn in $$(grep -oE '^[a-z].*\bsw_sys_[a-z0-9_]+\(' include/swan.h | grep -oE 'sw_sys_[a-z0-9_]+\(' | tr -d '(' | sort -u); do \
		for obj in $(LIB) $(WHOLE); do \
			flags=; if [ "$$obj" = "$(WHOLE)" ]; then flags=-Wl,--gc-sections; fi; \
			printf '#include "swan.h"\nvoid (*volatile keep)(void) = (void (*)(void)) %s;\nint main(void){return !keep;}\n' "$$fn" | \
				$(CC) -std=c11 -O2 -Iinclude -x c - -x none $$obj $$flags -o $(BUILD)/gc-system; \
			actual=$$($(NM) --defined-only $(BUILD)/gc-system | awk '$$3 ~ /^sw_/ {print $$3}'); \
			case "$(LIB)  $(VOLUME_FNS) " in "$$obj "*" $$fn "*) \
				[ "$$actual" != "$$(printf '%s\n' $(VOLUME_FNS))" ] || actual=$$fn ;; esac; \
			[ "$$actual" = "$$fn" ] || { echo "$$obj: expected $$fn, got $$actual"; exit 1; }; \
		done; \
	done
	@echo "check: system readers link independently in both builds"
	@NM='$(NM)' CC='$(CC)' bash tests/components-link.sh $(BUILD)/components '$(WAYLAND_LIBS)' $(LIB) $(WHOLE) $(SINGLE_O) \
		-- $(COMPONENTS:src/components/%.c=$(OBJ)/component-%.o) $(OBJ)/img.o
	@# sw_waveform's copy of sw_s and the app's, and none from other components.
	@$(CC) -std=c11 -O2 -ffunction-sections -fdata-sections -Iinclude -o $(BUILD)/gc-archive \
		tests/gc-waveform.c $(LIB) $(WAYLAND_LIBS) -lm -Wl,--gc-sections
	@copies=$$($(NM) $(BUILD)/gc-archive | grep -c ' sw_s$$'); [ "$$copies" -le 3 ] || \
		{ echo "check: an app with one component links $$copies copies of sw_s"; exit 1; }
	@echo "check: apps leave out the components they don't use in libswan.a too"
	@$(NM) -g --defined-only $(LIB) | awk 'NF == 3 { print $$3 }' | LC_ALL=C sort > $(BUILD)/exported.txt
	@if ! diff -u $(GEN)/public.txt $(BUILD)/exported.txt; then \
		echo "check: libswan.a exports differ from public headers (- declared only, + exported only)"; \
		exit 1; \
	fi
	@echo "check: libswan.a exports only what the public headers declare ($$(wc -l < $(BUILD)/exported.txt) functions)"

# Tests draw into memory with the canvas and font, no compositor needed.
# Golden images live in tests/golden; `make golden` rewrites them after a
# deliberate visual change, which then needs reviewing.
TEST_SOURCES := tests/text-test.c src/core/canvas.c src/core/tiny-font.c $(FONT_SOURCE)
$(TEST_BIN)/text-test: $(TEST_SOURCES) $(HEADERS) $(TEST_BIN)/stb.o | $(TEST_BIN)
	$(CC) $(CFLAGS) $(TEST_SANITIZE) -Isrc/core -Ithird_party/stb -o $@ $(TEST_SOURCES) $(TEST_BIN)/stb.o -lm
# Its JPEG writer shifts bits out of an int on purpose.
$(TEST_BIN)/stb.o: tests/stb.c | $(TEST_BIN)
	$(CC) -O2 -w $(TEST_SANITIZE) -fno-sanitize=shift -Ithird_party/stb -c -o $@ $<

# ui-test renders whole apps into memory: layout, themes and widgets.
UI_SOURCES := $(COMPONENTS) src/core/ui.c src/core/edit.c src/core/layout.c src/core/themes.c src/core/palette.c src/core/system-theme.c src/core/canvas.c src/core/path.c src/core/tiny-font.c \
	$(FONT_SOURCE) tests/golden.c
UI_TEST_SOURCES := tests/ui-test.c $(UI_SOURCES)
$(TEST_BIN)/ui-test: $(UI_TEST_SOURCES) $(HEADERS) tests/golden.h $(TEST_BIN)/stb.o | $(TEST_BIN)
	$(CC) $(CFLAGS) $(TEST_SANITIZE) -Iinclude -Isrc/core -Ithird_party/stb -o $@ $(UI_TEST_SOURCES) \
		$(TEST_BIN)/stb.o -lm

# Examples rendered headless (tests/example-test.c stands in for the window)
# and compared against tests/golden/example-NAME.png.
EXAMPLE_TESTS := dashboard form list
$(TEST_BIN)/example-%: examples/%.c tests/example-test.c $(UI_SOURCES) $(HEADERS) tests/golden.h \
		$(TEST_BIN)/stb.o | $(TEST_BIN)
	$(CC) $(CFLAGS) $(TEST_SANITIZE) -Iinclude -Isrc/core -Ithird_party/stb -o $@ $< \
		tests/example-test.c $(UI_SOURCES) $(TEST_BIN)/stb.o -lm
EXAMPLE_TEST_BINS := $(EXAMPLE_TESTS:%=$(TEST_BIN)/example-%)
EXAMPLE_ENV := SWAN_GOLDEN_DIR=tests/golden SWAN_OUT_DIR=$(TEST_BIN)

# Exercise sw_run itself without connecting to a compositor.
SHOT_SOURCES := tests/shot-test.c $(SOURCES) $(COMPONENTS) $(FONT_SOURCE)
$(TEST_BIN)/shot-test: $(SHOT_SOURCES) $(HEADERS) $(PROTOCOL_HEADERS) $(PROTOCOL_OBJECTS) $(URING_OBJECTS) $(TEST_BIN)/stb.o | $(TEST_BIN)
	$(CC) $(CFLAGS) $(TEST_SANITIZE) -Iinclude -Isrc/core -I$(GEN) -Ithird_party/stb $(URING_CFLAGS) $(WAYLAND_CFLAGS) \
		-o $@ $(SHOT_SOURCES) $(PROTOCOL_OBJECTS) $(URING_OBJECTS) $(TEST_BIN)/stb.o $(WAYLAND_LIBS) -lm

# Pictures: what they look like, broken ones, and the thread that reads them.
# It includes img.c, and gives up on an SVG sooner. Its own pictures are embedded from the root of the project.
IMG_TEST_SOURCES := tests/img-test.c tests/golden.c $(filter-out src/core/img.c,$(SOURCES)) $(COMPONENTS) $(FONT_SOURCE)
$(TEST_BIN)/img-test: $(IMG_TEST_SOURCES) src/core/img.c tests/picture.svg docs/gallery/swatches.png $(HEADERS) tests/golden.h $(PROTOCOL_HEADERS) $(PROTOCOL_OBJECTS) $(URING_OBJECTS) $(TEST_BIN)/stb.o | $(TEST_BIN)
	$(CC) $(CFLAGS) $(TEST_SANITIZE) $(if $(TEST_SANITIZE),-fsanitize=float-cast-overflow -fno-sanitize-recover=all -Wno-format-truncation) '-DSVG_MOST_WORK=(20 << 20)' -Iinclude -Isrc/core -I$(GEN) -I$(STB) $(URING_CFLAGS) $(WAYLAND_CFLAGS) \
		-o $@ $(IMG_TEST_SOURCES) $(PROTOCOL_OBJECTS) $(URING_OBJECTS) $(TEST_BIN)/stb.o $(WAYLAND_LIBS) -lm -pthread

# Timers, reads and watches on a real ring, without a window.
$(TEST_BIN)/io-test: tests/io-test.c src/core/io.c $(HEADERS) $(URING_OBJECTS) | $(TEST_BIN)
	$(CC) $(CFLAGS) $(TEST_SANITIZE) -DSETTLE_MS=20 -Iinclude -Isrc/core $(URING_CFLAGS) \
		-o $@ tests/io-test.c src/core/io.c $(URING_OBJECTS) -pthread

# Settings: loading, saving and what happens to the file.
$(TEST_BIN)/keep-test: tests/keep-test.c src/core/keep.c src/core/io.c $(HEADERS) $(URING_OBJECTS) | $(TEST_BIN)
	$(CC) $(CFLAGS) $(TEST_SANITIZE) -Iinclude -Isrc/core $(URING_CFLAGS) \
		-o $@ tests/keep-test.c src/core/keep.c src/core/io.c $(URING_OBJECTS)

$(TEST_BIN)/channel-test: tests/channel-test.c src/core/channel.c src/core/channel.h include/swan.h | $(TEST_BIN)
	$(CC) $(CFLAGS) $(TEST_SANITIZE) -Iinclude -o $@ tests/channel-test.c src/core/channel.c -pthread

# Tasks in components, with reads on a real ring.
$(TEST_BIN)/task-test: tests/task-test.c src/core/task.c src/core/task-thread.c src/core/work.c src/core/io.c $(UI_SOURCES) $(HEADERS) $(URING_OBJECTS) $(TEST_BIN)/stb.o | $(TEST_BIN)
	$(CC) $(CFLAGS) $(TEST_SANITIZE) -Iinclude -Isrc/core -Ithird_party/stb $(URING_CFLAGS) \
		-o $@ tests/task-test.c src/core/task.c src/core/task-thread.c src/core/work.c src/core/io.c $(UI_SOURCES) $(URING_OBJECTS) $(TEST_BIN)/stb.o -lm -pthread

# Channels that Swan empties, on a real ring, with a thread at the other end.
$(TEST_BIN)/channel-io-test: tests/channel-io-test.c src/core/channel-io.c src/core/channel.c src/core/io.c $(HEADERS) $(URING_OBJECTS) | $(TEST_BIN)
	$(CC) $(CFLAGS) $(TEST_SANITIZE) -Iinclude -Isrc/core $(URING_CFLAGS) \
		-o $@ tests/channel-io-test.c src/core/channel-io.c src/core/channel.c src/core/io.c $(URING_OBJECTS) -pthread

# Functions on other threads, and what is left when nobody waits for them.
$(TEST_BIN)/work-test: tests/work-test.c src/core/work.c src/core/io.c $(HEADERS) $(URING_OBJECTS) | $(TEST_BIN)
	$(CC) $(CFLAGS) $(TEST_SANITIZE) -Iinclude -Isrc/core $(URING_CFLAGS) \
		-o $@ tests/work-test.c src/core/work.c src/core/io.c $(URING_OBJECTS) -pthread

# Dead keys and Compose, with a table of its own.
$(TEST_BIN)/compose-test: tests/compose-test.c src/core/compose.c src/core/compose.h | $(TEST_BIN)
	$(CC) $(CFLAGS) $(TEST_SANITIZE) -Isrc/core $(WAYLAND_CFLAGS) \
		-o $@ tests/compose-test.c src/core/compose.c $(WAYLAND_LIBS)

$(TEST_BIN)/theme-test: tests/theme-test.c $(UI_SOURCES) $(HEADERS) tests/golden.h $(TEST_BIN)/stb.o | $(TEST_BIN)
	$(CC) $(CFLAGS) $(TEST_SANITIZE) -Iinclude -Isrc/core -Ithird_party/stb -o $@ tests/theme-test.c $(UI_SOURCES) \
		$(TEST_BIN)/stb.o -lm

# Stands in for libpulse and libsystemd, which the readers load by name.
$(TEST_BIN)/fake-libs.so: tests/fake-libs.c tests/fake-libs.h src/system/pulse.h | $(TEST_BIN)
	$(CC) $(CFLAGS) -shared -fPIC -o $@ $<
$(TEST_BIN)/system-test: tests/system-test.c tests/fake-libs.h $(SYSTEM_SOURCES) $(SYSTEM_HEADERS) $(TEST_BIN)/fake-libs.so | $(TEST_BIN)
	$(CC) $(CFLAGS) $(TEST_SANITIZE) -Iinclude -DSWAN_PULSE_LIBRARY='"./fake.so"' -DSWAN_SYSTEMD_LIBRARY='"./fake.so"' -DSWAN_PROC_ROOT='"proc"' -DSWAN_BLOCK_ROOT='"block"' -DSWAN_POWER_ROOT='"power"' \
		-DSWAN_HWMON_ROOT='"hwmon"' -DSWAN_BACKLIGHT_ROOT='"backlight"' -o $@ tests/system-test.c $(SYSTEM_SOURCES)

test: $(TEST_BIN)/work-test $(TEST_BIN)/channel-io-test $(TEST_BIN)/channel-test $(TEST_BIN)/system-test $(TEST_BIN)/io-test $(TEST_BIN)/keep-test $(TEST_BIN)/task-test $(TEST_BIN)/compose-test $(TEST_BIN)/theme-test $(TEST_BIN)/text-test $(TEST_BIN)/ui-test $(TEST_BIN)/shot-test $(TEST_BIN)/img-test $(EXAMPLE_TEST_BINS)
	@sh tests/cli-help.sh
	@sh tests/hot-reload.sh
	@sh tests/cli-install.sh
	@sh tests/cli-shot.sh
	@sh tests/cli-agent.sh
	@sh tests/cli-docs.sh
	@sh tests/cli-project.sh
	@sh tests/cli-update.sh
	@sh tests/cli-watch.sh
	@sh tests/swan-themes.sh
	@sh tests/cli-optional-shaders.sh
	@dir=$$(mktemp -d) || exit 1; trap 'rm -rf "$$dir"' EXIT; $(abspath $(TEST_BIN))/theme-test "$$dir"
	@dir=$$(mktemp -d) || exit 1; trap 'rm -rf "$$dir"' EXIT; cd "$$dir" && $(abspath $(TEST_BIN))/system-test $(abspath $(TEST_BIN))/fake-libs.so
	$(TEST_BIN)/io-test
	$(TEST_BIN)/keep-test
	$(TEST_BIN)/task-test
	$(TEST_BIN)/channel-test
	$(TEST_BIN)/channel-io-test
	$(TEST_BIN)/work-test
	$(TEST_BIN)/compose-test
	$(TEST_BIN)/shot-test $(TEST_BIN)/shot.png
	$(TEST_BIN)/text-test tests/golden $(TEST_BIN)
	$(TEST_BIN)/ui-test tests/golden $(TEST_BIN)
	$(TEST_BIN)/img-test tests/golden $(TEST_BIN)
	@for t in $(EXAMPLE_TEST_BINS); do $(EXAMPLE_ENV) $$t || exit 1; done
golden: $(TEST_BIN)/text-test $(TEST_BIN)/ui-test $(TEST_BIN)/img-test $(EXAMPLE_TEST_BINS)
	SWAN_UPDATE_GOLDEN=1 $(TEST_BIN)/text-test tests/golden $(TEST_BIN)
	SWAN_UPDATE_GOLDEN=1 $(TEST_BIN)/ui-test tests/golden $(TEST_BIN)
	SWAN_UPDATE_GOLDEN=1 $(TEST_BIN)/img-test tests/golden $(TEST_BIN)
	@for t in $(EXAMPLE_TEST_BINS); do SWAN_UPDATE_GOLDEN=1 $(EXAMPLE_ENV) $$t; done

# Broken files and text, made up by libFuzzer (tests/fuzz), for FUZZ_TIME seconds each. It needs Clang.
# What makes one fail is left in .build/fuzz/found. Once fixed, a picture goes in tests/broken, which
# img-test draws. The files it starts from are in tests/fuzz/seeds, and those it learned from in
# .build/fuzz/corpus. Try one alone with make fuzz FUZZ=svg, and a file with .build/fuzz/svg FILE.
FUZZ ?= picture svg palette keep paste
FUZZ_TIME ?= 60
FUZZ_CC ?= clang
FUZZ_DIR := $(BUILD)/fuzz
FUZZ_SANITIZE := -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all -fno-omit-frame-pointer
FUZZ_CFLAGS := -std=c11 -g -O1 $(FUZZ_SANITIZE) '-DSVG_MOST_WORK=(20 << 20)' -Iinclude -Isrc/core -I$(GEN) -I$(STB) $(URING_CFLAGS) $(WAYLAND_CFLAGS)
FUZZ_SOURCES := picture svg io ui edit layout themes palette system-theme canvas path tiny-font
FUZZ_OBJECTS := $(FUZZ_SOURCES:%=$(FUZZ_DIR)/obj/%.o) $(FUZZ_DIR)/obj/font-default.o
.PHONY: fuzz
fuzz: $(FUZZ:%=$(FUZZ_DIR)/%)
	@mkdir -p $(FUZZ_DIR)/found; failed=; for name in $(FUZZ); do \
		echo "fuzz: $$name, for $(FUZZ_TIME) s"; \
		corpus=$(FUZZ_DIR)/corpus/$$name; mkdir -p $$corpus; \
		dict=; if [ -f tests/fuzz/$$name.dict ]; then dict=-dict=tests/fuzz/$$name.dict; fi; \
		$(FUZZ_DIR)/$$name -max_total_time=$(FUZZ_TIME) -rss_limit_mb=1200 -timeout=10 -max_len=6000 $$dict \
			-artifact_prefix=$(FUZZ_DIR)/found/$$name- $$corpus tests/fuzz/seeds/$$name >$(FUZZ_DIR)/$$name.log 2>&1 || \
			{ failed="$$failed $$name"; grep -vE '^#[0-9]' $(FUZZ_DIR)/$$name.log | tail -40; }; \
		grep -E '^Done|DONE' $(FUZZ_DIR)/$$name.log || true; \
	done; \
	if [ -n "$$failed" ]; then echo "fuzz: these failed:$$failed. See $(FUZZ_DIR)/found"; exit 1; fi
# An archive, as palette.c there includes the real one and so replaces its object.
$(FUZZ_DIR)/%: tests/fuzz/%.c src/core/keep.c $(FUZZ_DIR)/libswan.a
	$(FUZZ_CC) $(FUZZ_CFLAGS) -Wall -Wextra -Werror -fsanitize=fuzzer -o $@ $< $(FUZZ_DIR)/libswan.a -lm
$(FUZZ_DIR)/libswan.a: $(FUZZ_OBJECTS) $(URING_OBJECTS)
	rm -f $@
	$(AR) rcs $@ $^
$(FUZZ_DIR)/obj/%.o: src/core/%.c $(HEADERS) | $(FUZZ_DIR)/obj
	$(FUZZ_CC) $(FUZZ_CFLAGS) -fsanitize=fuzzer-no-link -c -o $@ $<
$(FUZZ_DIR)/obj/%.o: $(GEN)/%.c | $(FUZZ_DIR)/obj
	$(FUZZ_CC) $(FUZZ_CFLAGS) -c -o $@ $<
$(FUZZ_DIR)/obj:
	mkdir -p $@

# Proofs about small parts of the C, with CBMC, which only these targets need. verify/README.md says
# how to get it and what the results mean. What it printed is in .build/verify.
.PHONY: verify verify-canvas
verify: verify-canvas
verify-canvas:
	@$(PYTHON) verify/run.py canvas

# compile_commands.json tells clangd (and other editor tooling) the include paths and
# flags each file is built with. It needs the generated protocol headers to exist.
COMPILE_CFLAGS := $(CFLAGS) $(WAYLAND_CFLAGS)
compile-commands: compile_commands.json
compile_commands.json: Makefile $(PROTOCOL_HEADERS) $(SYSTEM_SOURCES) $(wildcard tests/*.c src/components/*.c) $(CLI_SOURCES)
	@{ echo '['; sep=''; \
	for f in $(SOURCES) $(SYSTEM_SOURCES); do \
		printf '%b  {"directory": "%s", "file": "%s", "command": "%s %s -Iinclude -Isrc/core -I$(GEN) -I$(STB) $(URING_CFLAGS) -c %s"}' \
			"$$sep" '$(CURDIR)' "$$f" '$(CC)' '$(COMPILE_CFLAGS)' "$$f"; sep=',\n'; \
	done; \
	for f in $(wildcard tests/*.c); do \
		printf ',\n  {"directory": "%s", "file": "%s", "command": "%s %s -Iinclude -Isrc/core -Ithird_party/stb $(URING_CFLAGS) -c %s"}' \
			'$(CURDIR)' "$$f" '$(CC)' '$(CFLAGS)' "$$f"; \
	done; \
	for f in $(wildcard src/components/*.c); do \
		printf ',\n  {"directory": "%s", "file": "%s", "command": "%s %s -Iinclude -c %s"}' \
			'$(CURDIR)' "$$f" '$(CC)' '$(CFLAGS)' "$$f"; \
	done; \
	for f in $(CLI_SOURCES); do \
		printf ',\n  {"directory": "%s", "file": "%s", "command": "%s %s -c %s"}' \
			'$(CURDIR)' "$$f" '$(CC)' '$(CLI_CFLAGS)' "$$f"; \
	done; \
	printf '\n]\n'; } > $@
	@echo "wrote $@"

# tiny-font.c keeps mib's formatting so it stays easy to compare with mib. The book's
# pond-start.c is a shader that clang-format would join up. swan-icons.h is generated.
FORMAT_FILES := $(filter-out src/core/tiny-font.% include/swan-icons.h docs/tutorial/src/pond-start.c, \
	$(wildcard include/*.h src/*.c src/*/*.c src/*/*.h cli/*.c cli/*.h cli/templates/*.c cli/templates/*.h tests/*.c tests/*.h tests/fuzz/*.c verify/*.c \
	docs/listings/*.c docs/tutorial/*.c docs/tutorial/src/*.c) $(EXAMPLES:%=examples/%.c) $(SHOWCASE:%=showcase/%.c))
format:
	$(CLANG_FORMAT) -i $(FORMAT_FILES)
format-check:
	$(CLANG_FORMAT) --dry-run --Werror $(FORMAT_FILES)

# What GitHub does after a push, in a container, for the commit that is checked out.
ci:
	@python3 tools/ci.py
.PHONY: ci

clean:
	rm -rf $(BUILD) examples/.build $(EXAMPLES:%=examples/%) showcase/.build $(SHOWCASE:%=showcase/%) compile_commands.json
