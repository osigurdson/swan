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
PROTOCOLS := xdg-shell xdg-decoration-unstable-v1 viewporter fractional-scale-v1 cursor-shape-v1 tablet-unstable-v2
xdg-shell_XML := $(PROTOCOLS_DIR)/stable/xdg-shell/xdg-shell.xml
xdg-decoration-unstable-v1_XML := $(PROTOCOLS_DIR)/unstable/xdg-decoration/xdg-decoration-unstable-v1.xml
viewporter_XML := $(PROTOCOLS_DIR)/stable/viewporter/viewporter.xml
fractional-scale-v1_XML := $(PROTOCOLS_DIR)/staging/fractional-scale/fractional-scale-v1.xml
cursor-shape-v1_XML := $(PROTOCOLS_DIR)/staging/cursor-shape/cursor-shape-v1.xml
tablet-unstable-v2_XML := $(PROTOCOLS_DIR)/unstable/tablet/tablet-unstable-v2.xml
PROTOCOL_HEADERS := $(PROTOCOLS:%=$(GEN)/%-client-protocol.h)
PROTOCOL_OBJECTS := $(PROTOCOLS:%=$(OBJ)/%-protocol.o)

LIB := $(BUILD)/libswan.a
SOURCES := src/swan.c src/clipboard.c src/ui.c src/edit.c src/layout.c src/themes.c src/canvas.c src/tiny-font.c
COMPONENTS := $(wildcard components/*.c)
HEADERS := include/swan.h $(wildcard src/*.h)
FONT_SOURCE := $(GEN)/font-default.c
LIB_OBJECTS := $(SOURCES:src/%.c=$(OBJ)/%.o) $(COMPONENTS:components/%.c=$(OBJ)/component-%.o) \
	$(OBJ)/font-default.o $(PROTOCOL_OBJECTS)
EXAMPLES := blink battery cpu monitor dashboard search
SWAN_CLI := cli/swan

# Tests run with AddressSanitizer and UBSan; TEST_SANITIZE= turns them off.
TEST_SANITIZE ?= -fsanitize=address,undefined -fno-omit-frame-pointer

.PHONY: all examples examples-release check check-gc dist dist-files install uninstall install-cli FORCE \
	test golden compile-commands format format-check clean
.SECONDARY:
all: $(LIB) compile-commands

$(GEN) $(OBJ) $(TEST_BIN):
	mkdir -p $@

$(GEN)/%-client-protocol.h: | $(GEN)
	$(WAYLAND_SCANNER) client-header $($*_XML) $@
$(GEN)/%-protocol.c: | $(GEN)
	$(WAYLAND_SCANNER) private-code $($*_XML) $@

$(OBJ)/%-protocol.o: $(GEN)/%-protocol.c | $(OBJ)
	$(CC) $(CFLAGS) $(WAYLAND_CFLAGS) -c -o $@ $<

# GCC's default -O2 skips the full-frame clear with a runtime pixel count.
$(OBJ)/canvas.o: private CFLAGS += -ftree-vectorize
$(OBJ)/canvas.o: Makefile

$(OBJ)/%.o: src/%.c $(HEADERS) $(PROTOCOL_HEADERS) | $(OBJ)
	$(CC) $(CFLAGS) -Iinclude -Isrc -I$(GEN) $(WAYLAND_CFLAGS) -c -o $@ $<

# Shipped components see only include/, like an app, so they can only use
# what an app could.
$(OBJ)/component-%.o: components/%.c include/swan.h | $(OBJ)
	$(CC) $(CFLAGS) -Iinclude -c -o $@ $<

# The built-in font: fonts/default.tvf (a subset of JetBrains Mono Nerd Font,
# made by mib's tools/subset-font.py) compiled in as C data. An app-chosen font
# would come through the same tiny_font_open(data, size) call.
$(FONT_SOURCE): fonts/default.tvf tools/embed-font.py | $(GEN)
	$(PYTHON) tools/embed-font.py $< $@ font_default
$(OBJ)/font-default.o: $(FONT_SOURCE) | $(OBJ)
	$(CC) $(CFLAGS) -c -o $@ $<

# The library is one relocatable object with every symbol except swan_* and
# swan_* made local, so apps can only reach what swan.h declares.
$(LIB): $(LIB_OBJECTS)
	$(LD) -r -o $(OBJ)/libswan.o $(LIB_OBJECTS)
	$(OBJCOPY) -w --keep-global-symbol='swan_*'  $(OBJ)/libswan.o
	rm -f $@
	$(AR) rcs $@ $(OBJ)/libswan.o

# examples/ is a swan project, one UI per .c file, linked to this checkout by
# the relative path in its .swan-local. So the examples build the way any app
# does: the swan command, against .build/dist. Binaries land next to their
# sources (examples/blink), optimised and stripped with examples-release.
examples:
	@cd examples && $(CURDIR)/$(SWAN_CLI) build --debug
examples-release:
	@cd examples && $(CURDIR)/$(SWAN_CLI) build

# One version of swan as it's installed, in .build/dist/: the header, the
# library's sources with the files they're generated from already generated
# (Wayland protocol glue, the embedded font), the licences, the starter and the
# examples. The swan command builds the library from these sources the first time
# a project uses it, and swan init --project copies them into the project. A
# linked checkout (swan link) uses this directory too, plus lib/: the library
# already built, and swan.pc for check-gc. lib/ isn't installed.
# Function and data sections let apps drop the parts they don't use; -fPIC lets
# it link into the PIE executables most compilers make by default.
SWAN_VERSION := 0.1.0
DIST_OPT := -O2 -g -fPIC -ffunction-sections -fdata-sections
DIST ?= $(BUILD)/dist
GENERATED := $(PROTOCOLS:%=%-client-protocol.h) $(PROTOCOLS:%=%-protocol.c) font-default.c
DIST_FILES := $(DIST)/lib/libswan.a $(DIST)/lib/pkgconfig/swan.pc $(DIST)/include/swan.h \
	$(SOURCES:%=$(DIST)/%) $(patsubst %,$(DIST)/%,$(wildcard src/*.h)) $(COMPONENTS:%=$(DIST)/%) \
	$(GENERATED:%=$(DIST)/generated/%) \
	$(DIST)/templates/bar.c $(EXAMPLES:%=$(DIST)/examples/%.c) \
	$(DIST)/licenses/LICENSE $(DIST)/licenses/OFL.txt $(DIST)/licenses/NERD-FONTS-LICENSE.txt \
	$(DIST)/VERSION
dist:
	@$(MAKE) --no-print-directory BUILD=$(BUILD)/dist-build DIST=$(DIST) OPT="$(DIST_OPT)" dist-files
	@# Drop files that are no longer part of it, so install never ships them.
	@find $(DIST) -type f | while read -r f; do \
		case " $(DIST_FILES) " in *" $$f "*) ;; *) rm -f "$$f" ;; esac; \
	done; find $(DIST) -type d -empty -delete
dist-files: $(DIST_FILES)

$(DIST)/lib/libswan.a: $(LIB)
	install -Dm644 $< $@
$(DIST)/lib/pkgconfig/swan.pc: cli/swan.pc.in Makefile
	@mkdir -p $(@D)
	sed 's/@VERSION@/$(SWAN_VERSION)/' $< > $@
$(DIST)/include/%: include/%
	install -Dm644 $< $@
$(DIST)/src/%: src/%
	install -Dm644 $< $@
$(DIST)/components/%: components/%
	install -Dm644 $< $@
$(DIST)/generated/%: $(GEN)/%
	install -Dm644 $< $@
$(DIST)/templates/%: cli/templates/%
	install -Dm644 $< $@
$(DIST)/examples/%: examples/%
	install -Dm644 $< $@
$(DIST)/licenses/LICENSE: LICENSE
	install -Dm644 $< $@
$(DIST)/licenses/%: fonts/%
	install -Dm644 $< $@
# Rewritten only when its contents change, so an unchanged dist stays a no-op.
# source= changes with any edit, so the swan command knows to rebuild its
# cached library even when the version and commit are the same.
$(DIST)/VERSION: FORCE
	@mkdir -p $(@D)
	@printf 'version=%s\ncommit=%s\nsource=%s\n' '$(SWAN_VERSION)' \
		"$$(git describe --always --dirty 2>/dev/null || echo unknown)" \
		"$$(cat $(SOURCES) $(HEADERS) $(COMPONENTS) fonts/default.tvf | cksum | cut -d' ' -f1)" > $@.tmp
	@if cmp -s $@.tmp $@; then rm $@.tmp; else mv $@.tmp $@; fi
FORCE:

# make install: the swan command and this version of swan. Run as a normal
# user it installs into ~/.local (no sudo), and as root into /usr/local.
# Packagers set PREFIX and DESTDIR, e.g. make install PREFIX=/usr DESTDIR="$pkgdir".
# Like semver, installing replaces the version in the same series (0.1.x before
# 1.0, then 1.x) and clears its cached library build; a new series (0.2.0) is
# added next to the others, so projects pinned to an older one keep building.
DEFAULT_PREFIX := $(if $(filter 0,$(shell id -u)),/usr/local,$(HOME)/.local)
PREFIX ?= $(DEFAULT_PREFIX)
BINDIR ?= $(PREFIX)/bin
# ~/.local/share, or $XDG_DATA_HOME if it's set, where the swan command looks first.
DATADIR ?= $(if $(and $(XDG_DATA_HOME),$(filter $(HOME)/.local,$(PREFIX))),$(XDG_DATA_HOME),$(PREFIX)/share)
SWAN_DATA = $(DESTDIR)$(DATADIR)/swan
SWAN_CACHE = $${XDG_CACHE_HOME:-$$HOME/.cache}/swan
SWAN_MAJOR := $(word 1,$(subst ., ,$(SWAN_VERSION)))
SWAN_SERIES := $(if $(filter 0,$(SWAN_MAJOR)),0.$(word 2,$(subst ., ,$(SWAN_VERSION))),$(SWAN_MAJOR))

install: dist
	@set -e; dest='$(SWAN_DATA)/$(SWAN_VERSION)'; \
	rm -rf "$$dest.new"; mkdir -p "$$dest.new"; \
	cp -R $(DIST)/. "$$dest.new"; rm -rf "$$dest.new/lib"; \
	for old in '$(SWAN_DATA)'/$(SWAN_SERIES).*; do \
		case $$old in *.new) continue ;; esac; \
		[ -d "$$old" ] || continue; \
		[ "$$old" = "$$dest" ] || echo "replacing swan $${old##*/}"; \
		rm -rf "$$old"; \
		if [ -z '$(DESTDIR)' ]; then rm -rf "$(SWAN_CACHE)/$${old##*/}"; fi; \
	done; \
	mv "$$dest.new" "$$dest"; \
	sed 's/^SWAN_CLI_VERSION=.*/SWAN_CLI_VERSION=$(SWAN_VERSION)/' cli/swan > '$(BUILD)/swan-cli'; \
	install -Dm755 '$(BUILD)/swan-cli' '$(DESTDIR)$(BINDIR)/swan'; \
	echo "installed swan $(SWAN_VERSION): $(DESTDIR)$(BINDIR)/swan and $$dest"; \
	others=$$(cd '$(SWAN_DATA)' && ls -d */ 2>/dev/null | tr -d / | grep -vxF '$(SWAN_VERSION)' | tr '\n' ' '); \
	[ -z "$$others" ] || echo "also installed: $$others(make uninstall removes every version)"
	@if [ -z '$(DESTDIR)' ]; then case ":$$PATH:" in *':$(BINDIR):'*) ;; *) \
		echo "warning: $(BINDIR) isn't on your PATH. Add it in your shell's config, e.g.:"; \
		echo '  export PATH="$(BINDIR):$$PATH"' ;; esac; fi

# Removes the swan command, every installed version and the cached library builds.
uninstall:
	rm -f '$(DESTDIR)$(BINDIR)/swan'
	rm -rf '$(SWAN_DATA)'
	@if [ -z '$(DESTDIR)' ]; then rm -rf "$(SWAN_CACHE)"; fi

# For working on the swan command: links it rather than copying it, so edits to
# cli/swan take effect at once. make install still provides the library.
install-cli:
	mkdir -p $(HOME)/.local/bin
	ln -sf $(CURDIR)/cli/swan $(HOME)/.local/bin/swan

# Use the release link flags but keep symbols so nm can check the result.
GC_PKG := PKG_CONFIG_PATH=$(DIST)/lib/pkgconfig $(PKG_CONFIG)
check-gc: dist
	@set -e; for e in blink battery monitor waveform; do \
		source=examples/$$e.c; expected=; \
		case $$e in \
			battery) expected=swan_battery ;; \
			monitor) expected=swan_graph_with ;; \
			waveform) source=tests/gc-waveform.c; expected=swan_waveform_with ;; \
		esac; \
		$(CC) -std=c11 -O2 $$($(GC_PKG) --cflags swan) -o $(BUILD)/gc-$$e $$source \
			$$($(GC_PKG) --libs swan); \
		found=$$($(NM) --defined-only $(BUILD)/gc-$$e | \
			awk '$$3 ~ /^swan_(battery|graph_with|waveform_with)$$/ {print $$3}'); \
		if [ "$$found" != "$$expected" ]; then \
			echo "check: $$e linked [$$found], expected [$$expected]"; exit 1; \
		fi; \
	done
	@$(CC) -std=c11 -Wall -Wextra -Werror $$($(GC_PKG) --cflags swan) -o $(BUILD)/gc-template \
		cli/templates/bar.c $$($(GC_PKG) --libs swan)
	@echo "check: apps link only the battery, graph and waveform components they use"

# Exported symbols must be exactly the functions swan.h declares.
check: $(LIB) check-gc
	@$(NM) -g --defined-only $(LIB) | awk 'NF == 3 { print $$3 }' | sort > $(BUILD)/exported.txt
	@grep -E '^[a-z][a-z0-9_ *]*\bswan_[a-z0-9_]+\(' include/swan.h | \
		grep -oE 'swan_[a-z0-9_]+\(' | tr -d '(' | sort -u > $(BUILD)/declared.txt
	@if ! diff -u $(BUILD)/declared.txt $(BUILD)/exported.txt; then \
		echo "check: libswan.a exports differ from swan.h (- declared only, + exported only)"; \
		exit 1; \
	fi
	@echo "check: libswan.a exports only what swan.h declares ($$(wc -l < $(BUILD)/exported.txt) functions)"

# Tests draw into memory with the canvas and font, no compositor needed.
# Golden images live in tests/golden; `make golden` rewrites them after a
# deliberate visual change, which then needs reviewing.
TEST_SOURCES := tests/text-test.c src/canvas.c src/tiny-font.c $(FONT_SOURCE)
$(TEST_BIN)/text-test: $(TEST_SOURCES) $(HEADERS) $(TEST_BIN)/stb.o | $(TEST_BIN)
	$(CC) $(CFLAGS) $(TEST_SANITIZE) -Isrc -Ithird_party/stb -o $@ $(TEST_SOURCES) $(TEST_BIN)/stb.o -lm
$(TEST_BIN)/stb.o: tests/stb.c | $(TEST_BIN)
	$(CC) -O2 -w $(TEST_SANITIZE) -Ithird_party/stb -c -o $@ $<

# ui-test renders whole apps into memory: layout, themes and widgets.
UI_SOURCES := $(COMPONENTS) src/ui.c src/edit.c src/layout.c src/themes.c src/canvas.c src/tiny-font.c \
	$(FONT_SOURCE) tests/golden.c
UI_TEST_SOURCES := tests/ui-test.c $(UI_SOURCES)
$(TEST_BIN)/ui-test: $(UI_TEST_SOURCES) $(HEADERS) tests/golden.h $(TEST_BIN)/stb.o | $(TEST_BIN)
	$(CC) $(CFLAGS) $(TEST_SANITIZE) -Iinclude -Isrc -Ithird_party/stb -o $@ $(UI_TEST_SOURCES) \
		$(TEST_BIN)/stb.o -lm

# Examples rendered headless (tests/example-test.c stands in for the window)
# and compared against tests/golden/example-NAME.png.
EXAMPLE_TESTS := dashboard
$(TEST_BIN)/example-%: examples/%.c tests/example-test.c $(UI_SOURCES) $(HEADERS) tests/golden.h \
		$(TEST_BIN)/stb.o | $(TEST_BIN)
	$(CC) $(CFLAGS) $(TEST_SANITIZE) -Iinclude -Isrc -Ithird_party/stb -o $@ $< \
		tests/example-test.c $(UI_SOURCES) $(TEST_BIN)/stb.o -lm
EXAMPLE_TEST_BINS := $(EXAMPLE_TESTS:%=$(TEST_BIN)/example-%)
EXAMPLE_ENV := SWAN_GOLDEN_DIR=tests/golden SWAN_OUT_DIR=$(TEST_BIN)

test: $(TEST_BIN)/text-test $(TEST_BIN)/ui-test $(EXAMPLE_TEST_BINS)
	$(TEST_BIN)/text-test tests/golden $(TEST_BIN)
	$(TEST_BIN)/ui-test tests/golden $(TEST_BIN)
	@for t in $(EXAMPLE_TEST_BINS); do $(EXAMPLE_ENV) $$t || exit 1; done
golden: $(TEST_BIN)/text-test $(TEST_BIN)/ui-test $(EXAMPLE_TEST_BINS)
	SWAN_UPDATE_GOLDEN=1 $(TEST_BIN)/text-test tests/golden $(TEST_BIN)
	SWAN_UPDATE_GOLDEN=1 $(TEST_BIN)/ui-test tests/golden $(TEST_BIN)
	@for t in $(EXAMPLE_TEST_BINS); do SWAN_UPDATE_GOLDEN=1 $(EXAMPLE_ENV) $$t; done

# compile_commands.json tells clangd (and other editor tooling) the include paths and
# flags each file is built with. It needs the generated protocol headers to exist.
COMPILE_CFLAGS := $(CFLAGS) $(WAYLAND_CFLAGS)
compile-commands: compile_commands.json
compile_commands.json: Makefile $(PROTOCOL_HEADERS) $(wildcard tests/*.c components/*.c)
	@{ echo '['; sep=''; \
	for f in $(SOURCES); do \
		printf '%b  {"directory": "%s", "file": "%s", "command": "%s %s -Iinclude -Isrc -I$(GEN) -c %s"}' \
			"$$sep" '$(CURDIR)' "$$f" '$(CC)' '$(COMPILE_CFLAGS)' "$$f"; sep=',\n'; \
	done; \
	for f in $(wildcard tests/*.c); do \
		printf ',\n  {"directory": "%s", "file": "%s", "command": "%s %s -Iinclude -Isrc -Ithird_party/stb -c %s"}' \
			'$(CURDIR)' "$$f" '$(CC)' '$(CFLAGS)' "$$f"; \
	done; \
	for f in $(wildcard components/*.c); do \
		printf ',\n  {"directory": "%s", "file": "%s", "command": "%s %s -Iinclude -c %s"}' \
			'$(CURDIR)' "$$f" '$(CC)' '$(CFLAGS)' "$$f"; \
	done; \
	printf '\n]\n'; } > $@
	@echo "wrote $@"

# tiny-font.c keeps mib's formatting so it stays easy to compare with mib.
FORMAT_FILES := src/swan.c src/clipboard.c src/ui.c src/edit.c src/layout.c src/canvas.c cli/templates/bar.c $(wildcard components/*.c) $(filter-out src/tiny-font.h,$(wildcard src/*.h)) include/swan.h $(EXAMPLES:%=examples/%.c) $(wildcard tests/*-test.c) tests/golden.c tests/golden.h
format:
	$(CLANG_FORMAT) -i $(FORMAT_FILES)
format-check:
	$(CLANG_FORMAT) --dry-run --Werror $(FORMAT_FILES)

clean:
	rm -rf $(BUILD) examples/.build $(EXAMPLES:%=examples/%) compile_commands.json
