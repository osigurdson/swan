# swan: build the library, the examples, the tests, and the library/app boundary check.
CC ?= cc
LD ?= ld
AR ?= ar
OBJCOPY ?= objcopy
NM ?= nm
PKG_CONFIG ?= pkg-config
WAYLAND_SCANNER ?= wayland-scanner
CLANG_FORMAT ?= clang-format

PYTHON ?= python3

BUILD := .build
GEN := $(BUILD)/generated
OBJ := $(BUILD)/obj
TEST_BIN := $(BUILD)/tests

CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic -Werror
WAYLAND_CFLAGS := $(shell $(PKG_CONFIG) --cflags wayland-client)
WAYLAND_LIBS := $(shell $(PKG_CONFIG) --libs wayland-client)
PROTOCOLS_DIR := $(shell $(PKG_CONFIG) --variable=pkgdatadir wayland-protocols)

# Cursor-shape refers to the tablet-tool interface, so its glue is needed too.
PROTOCOLS := xdg-shell viewporter fractional-scale-v1 cursor-shape-v1 tablet-unstable-v2
xdg-shell_XML := $(PROTOCOLS_DIR)/stable/xdg-shell/xdg-shell.xml
viewporter_XML := $(PROTOCOLS_DIR)/stable/viewporter/viewporter.xml
fractional-scale-v1_XML := $(PROTOCOLS_DIR)/staging/fractional-scale/fractional-scale-v1.xml
cursor-shape-v1_XML := $(PROTOCOLS_DIR)/staging/cursor-shape/cursor-shape-v1.xml
tablet-unstable-v2_XML := $(PROTOCOLS_DIR)/unstable/tablet/tablet-unstable-v2.xml
PROTOCOL_HEADERS := $(PROTOCOLS:%=$(GEN)/%-client-protocol.h)
PROTOCOL_OBJECTS := $(PROTOCOLS:%=$(OBJ)/%-protocol.o)

LIB := $(BUILD)/libswan.a
SOURCES := src/swan.c src/canvas.c src/tiny-font.c
HEADERS := include/swan.h $(wildcard src/*.h)
FONT_SOURCE := $(GEN)/font-default.c
LIB_OBJECTS := $(SOURCES:src/%.c=$(OBJ)/%.o) $(OBJ)/font-default.o $(PROTOCOL_OBJECTS)
EXAMPLES := blink

# Tests run with AddressSanitizer and UBSan; TEST_SANITIZE= turns them off.
TEST_SANITIZE ?= -fsanitize=address,undefined -fno-omit-frame-pointer

.PHONY: all examples check test golden compile-commands format format-check clean
.SECONDARY:
all: $(LIB) examples compile-commands
examples: $(EXAMPLES)

$(GEN) $(OBJ) $(TEST_BIN):
	mkdir -p $@

$(GEN)/%-client-protocol.h: | $(GEN)
	$(WAYLAND_SCANNER) client-header $($*_XML) $@
$(GEN)/%-protocol.c: | $(GEN)
	$(WAYLAND_SCANNER) private-code $($*_XML) $@

$(OBJ)/%-protocol.o: $(GEN)/%-protocol.c | $(OBJ)
	$(CC) $(CFLAGS) $(WAYLAND_CFLAGS) -c -o $@ $<

$(OBJ)/%.o: src/%.c $(HEADERS) $(PROTOCOL_HEADERS) | $(OBJ)
	$(CC) $(CFLAGS) -Iinclude -Isrc -I$(GEN) $(WAYLAND_CFLAGS) -c -o $@ $<

# The built-in font: fonts/default.tvf (a subset of JetBrains Mono Nerd Font,
# made by mib's tools/subset-font.py) compiled in as C data. An app-chosen font
# would come through the same tiny_font_open(data, size) call.
$(FONT_SOURCE): fonts/default.tvf tools/embed-font.py | $(GEN)
	$(PYTHON) tools/embed-font.py $< $@ font_default
$(OBJ)/font-default.o: $(FONT_SOURCE) | $(OBJ)
	$(CC) $(CFLAGS) -c -o $@ $<

# The library is one relocatable object with every symbol except swan_* and
# ui_* made local, so apps can only reach what swan.h declares.
$(LIB): $(LIB_OBJECTS)
	$(LD) -r -o $(OBJ)/libswan.o $(LIB_OBJECTS)
	$(OBJCOPY) -w --keep-global-symbol='swan_*' --keep-global-symbol='ui_*' $(OBJ)/libswan.o
	rm -f $@
	$(AR) rcs $@ $(OBJ)/libswan.o

# Apps see include/ and nothing else from swan.
$(EXAMPLES): %: examples/%.c include/swan.h $(LIB)
	$(CC) $(CFLAGS) -Iinclude -o $@ $< $(LIB) $(WAYLAND_LIBS)

# Exported symbols must be exactly the functions swan.h declares.
check: $(LIB)
	@$(NM) -g --defined-only $(LIB) | awk 'NF == 3 { print $$3 }' | sort > $(BUILD)/exported.txt
	@grep -oE '\b(swan|ui)_[a-z_]+\(' include/swan.h | tr -d '(' | sort -u > $(BUILD)/declared.txt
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

test: $(TEST_BIN)/text-test
	$(TEST_BIN)/text-test tests/golden $(TEST_BIN)
golden: $(TEST_BIN)/text-test
	SWAN_UPDATE_GOLDEN=1 $(TEST_BIN)/text-test tests/golden $(TEST_BIN)

# compile_commands.json tells clangd (and other editor tooling) the include paths and
# flags each file is built with. It needs the generated protocol headers to exist.
COMPILE_CFLAGS := $(CFLAGS) $(WAYLAND_CFLAGS)
compile-commands: compile_commands.json
compile_commands.json: Makefile $(PROTOCOL_HEADERS) $(wildcard examples/*.c tests/*.c)
	@{ echo '['; sep=''; \
	for f in $(SOURCES); do \
		printf '%b  {"directory": "%s", "file": "%s", "command": "%s %s -Iinclude -Isrc -I$(GEN) -c %s"}' \
			"$$sep" '$(CURDIR)' "$$f" '$(CC)' '$(COMPILE_CFLAGS)' "$$f"; sep=',\n'; \
	done; \
	for f in $(wildcard tests/*.c); do \
		printf ',\n  {"directory": "%s", "file": "%s", "command": "%s %s -Isrc -Ithird_party/stb -c %s"}' \
			'$(CURDIR)' "$$f" '$(CC)' '$(CFLAGS)' "$$f"; \
	done; \
	for f in $(wildcard examples/*.c); do \
		printf ',\n  {"directory": "%s", "file": "%s", "command": "%s %s -Iinclude -c %s"}' \
			'$(CURDIR)' "$$f" '$(CC)' '$(CFLAGS)' "$$f"; \
	done; \
	printf '\n]\n'; } > $@
	@echo "wrote $@"

# tiny-font.c keeps mib's formatting so it stays easy to compare with mib.
FORMAT_FILES := src/swan.c src/canvas.c $(filter-out src/tiny-font.h,$(wildcard src/*.h)) include/swan.h $(wildcard examples/*.c tests/*-test.c)
format:
	$(CLANG_FORMAT) -i $(FORMAT_FILES)
format-check:
	$(CLANG_FORMAT) --dry-run --Werror $(FORMAT_FILES)

clean:
	rm -rf $(BUILD) $(EXAMPLES) compile_commands.json
