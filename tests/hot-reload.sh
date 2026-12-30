#!/bin/sh
# Test the loader, fresh state and ordinary main without Wayland.
set -eu
root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT HUP INT TERM
cd "$dir"
cat > module.c <<'EOF'
#include "swan.h"
#include <assert.h>
#include <stdio.h>
#ifndef NAME
#define NAME "hot-test"
#define WIDTH 0
#define MOST 0
#endif
static _Thread_local int *local;
static bool tick(sw_io *io, void *p) {
    (void)io;
    assert(p == local);
    printf("tick %d\n", LABEL);
    return false;
}
static void start(sw_io *io, void *p) {
    assert(p == local);
    sw_io_every(io, 1000, tick);
}
#if LABEL == 2
static bool step(void *p) {
    assert(p == local);
    return true;
}
#endif
static void draw(sw_ui *ui, void *p) {
    (void)ui;
    assert(p == local);
    printf("%d:%d\n", LABEL, ++*(int *)p);
}
#ifdef SWAN_HOT_ARGS
#include <getopt.h>
#include <string.h>
int main(int argc, char **argv) {
    assert(argc == 4 && !argv[argc]);
    assert(!strcmp(argv[0], "demo"));
    assert(getopt(argc, argv, "n:") == 'n');
    assert(!strcmp(optarg, "two words"));
    assert(!strcmp(argv[3], ""));
    optarg[0] = 'X';
#else
int main(void) {
#endif
    int state = 10;
    local = &state;
    FILE *file = tmpfile();
    assert(file);
    int status = sw_run(&(sw_app){ .name = NAME,
                                   .width = WIDTH,
                                   .max_width = MOST,
                                   .start = start,
                                   .max_fps = LABEL == 2 ? 60 : 0,
#if LABEL == 2
                                   .step = step,
                                   .steps_per_second = 90,
#endif
                                   .draw = draw,
                                   .state = &state,
                                   .style = SW_STYLE(sw_s.p(LABEL)) });
    assert(!fclose(file));
    printf("cleanup %d\n", LABEL);
    return status;
}
EOF
cat > stub.c <<'EOF'
#define SWAN_BACKDROP
#include "swan.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct sw_ui {
    int releases;
};
static sw_ui window;
static int lines, backdrops;

/* Just enough of io.c: one watch for the host, and one timer per module. */
typedef bool (*event_fn)(sw_io *io, void *state);
struct sw_io {
    void *state, *data;
    void (*call)(void *data, void (*run)(void *arg), void *arg);
    event_fn timer, watch;
};
static sw_io host, *module;
static int opened;
int sw_io_every(sw_io *io, int ms, event_fn fn) {
    assert(io != &host && ms == 1000);
    io->timer = fn;
    return 1;
}
int sw_io_watch(sw_io *io, const char *path, event_fn fn) {
    assert(io == &host && strstr(path, "/current"));
    io->watch = fn;
    return 1;
}
sw_io *sw_io_open(sw_io *parent, void *state,
                  void (*call)(void *data, void (*run)(void *arg), void *arg),
                  void *data) {
    assert(parent == &host && !module);
    module = calloc(1, sizeof *module);
    assert(module);
    *module = (sw_io){ .state = state, .call = call, .data = data };
    opened++;
    return module;
}
sw_io *sw_io_bind(sw_ui *ui, sw_io *io) {
    assert(ui == &window);
    static sw_io *current = &host;
    sw_io *old = current;
    current = io;
    return old;
}
void sw_io_close(sw_io *io) {
    assert(io == module);
    free(module);
    module = NULL;
}
static void begin(const sw_app *app) {
    host.state = app->state;
    app->start(&host, app->state);
    assert(host.watch && opened == 1);
}
void sw_release_surfaces(sw_ui *ui) {
    assert(ui == &window);
    ui->releases++;
}
void sw_backdrop(sw_ui *ui, void (*draw)(sw_ui *, void *), void *state) {
    backdrops++;
    draw(ui, state);
}
sw_rect sw_window_rect(sw_ui *ui) {
    (void)ui;
    return (sw_rect){ 0, 0, 320, 120 };
}
int sw_text_height(sw_ui *ui) {
    (void)ui;
    return 16;
}
int sw_text_width(sw_ui *ui, const char *s) {
    (void)ui;
    return (int)strlen(s) * 8;
}
uint32_t sw_argb(sw_ui *ui, sw_color role) {
    (void)ui;
    return role;
}
void sw_fill(sw_ui *ui, sw_rect r, int radius, sw_color color) {
    (void)ui;
    (void)r;
    (void)radius;
    assert(color == SW_ERROR || color == SW_BASE_200);
}
void sw_fill_argb(sw_ui *ui, sw_rect r, int radius, uint32_t argb) {
    (void)ui;
    (void)r;
    (void)radius;
    assert(argb >> 24);
}
void sw_text(sw_ui *ui, int x, int y, const char *s, sw_color color) {
    (void)ui;
    (void)x;
    (void)y;
    assert(color == (lines ? SW_BASE_CONTENT : SW_ERROR));
    assert(!strcmp(s, lines ? "missing semicolon" : "demo.c:4"));
    lines++;
}

static void run_timer(void *arg) {
    sw_io *io = arg;
    assert(!io->timer(io, io->state));
}
static void fire(void) {
    assert(module && module->timer);
    module->call(module->data, run_timer, module);
}
static void publish(const char *name) {
    FILE *f = fopen("current.new", "w");
    assert(f);
    if (*name == '!')
        fprintf(f, "%s\n", name);
    else
        fprintf(f, "%s/%s\n", getenv("HOT_TEST_DIR"), name);
    assert(!fclose(f));
    assert(!rename("current.new", "current"));
}

int sw_run(const sw_app *app) {
    begin(app);
    fire();
    app->draw(&window, app->state);
    assert(app->max_fps == 0);
    assert(app->style.list[1].value == 4);
    assert(!app->step(app->state) && !app->steps_per_second);
    publish("!demo.c:4: error: missing semicolon");
    assert(host.watch(&host, app->state));
    app->draw(&window, app->state);
    assert(lines == 2 && backdrops == 1);
    assert(!window.releases);
    publish("2.so");
    assert(host.watch(&host, app->state));
    assert(opened == 2);
    fire();
    app->draw(&window, app->state);
    assert(lines == 2 && backdrops == 1);
    assert(app->max_fps == 60);
    assert(app->style.list[1].value == 8);
    assert(window.releases == 1);
    assert(app->step(app->state) && app->steps_per_second == 90);
    publish("missing.so");
    assert(!host.watch(&host, app->state));
    fire();
    app->draw(&window, app->state);
    sw_io_close(module); /* sw_run frees every scope */
    return 0;
}
EOF
printf 'tick 1\n1:11\n1:12\ncleanup 1\ntick 2\n2:11\ntick 2\n2:12\ncleanup 2\n' >expected
for arg_flag in '' -DSWAN_HOT_ARGS; do
	for label in 1 2; do
		${CC:-cc} -std=c11 -Wall -Wextra -Wpedantic -Werror -I"$root/include" \
			${arg_flag:+"$arg_flag"} -fPIC -shared -Dsw_run=sw_hot_run -DLABEL=$label \
			module.c -o "$label.so"
	done
	${CC:-cc} -std=c11 -Wall -Wextra -Wpedantic -Werror -I"$root/include" \
		${arg_flag:+"$arg_flag"} "$root/cli/templates/hot-host.c" stub.c -rdynamic -pthread -ldl -o host
	printf '%s/1.so\n' "$dir" >current
	HOT_TEST_DIR="$dir" ./host "$dir/current" demo -n "two words" "" > actual
	diff -u expected actual
done


cat > release.c <<'EOF'
#include "swan.h"
#include <assert.h>
int sw_io_every(sw_io *io, int ms, bool (*fn)(sw_io *io, void *state)) {
    (void)io;
    (void)ms;
    (void)fn;
    return 1;
}
int sw_run(const sw_app *app) {
    assert(app->state);
    app->draw(NULL, app->state);
    return 0;
}
EOF
${CC:-cc} -std=c11 -Wall -Wextra -Wpedantic -Werror -I"$root/include" \
	-DLABEL=1 module.c release.c -o release
./release >actual
printf '1:11\ncleanup 1\n' >expected
diff -u expected actual

# Other window options need a new window. Its process id stays the same, the main
# functions finish first, and a new size replaces the one the window had.
cat > window.c <<'EOF'
#define _POSIX_C_SOURCE 200809L
#include <unistd.h>
#define sw_run stub_run
#include "stub.c"
#undef sw_run
int sw_run(const sw_app *app) {
    const char *size = getenv("SWAN_SIZE_FILE");
    begin(app);
    app->draw(&window, app->state);
    printf("%s %d of %d %d %s\n", app->name, app->width, app->max_width,
           getpid() == atoi(getenv("HOT_PID")),
           access(size, F_OK) ? "own size" : "kept size");
    if (!strcmp(app->name, "wide")) {
        sw_io_close(module);
        return 0;
    }
    publish(!strcmp(app->name, "hot-test") ? "named.so"
            : app->max_width               ? "wide.so"
                                           : "capped.so");
    host.watch(&host, app->state);
    assert(!"a new window");
    return 1;
}
EOF
module() {
	${CC:-cc} -std=c11 -Wall -Wextra -Wpedantic -Werror -I"$root/include" -fPIC -shared \
		-Dsw_run=sw_hot_run -DLABEL="$2" -DNAME="\"$3\"" -DWIDTH="$4" -DMOST="$5" module.c -o "$1.so"
}
module first 1 hot-test 0 0
module named 2 named 0 0
module capped 4 named 0 500
module wide 3 wide 400 500
${CC:-cc} -std=c11 -Wall -Wextra -Wpedantic -Werror -I"$root/include" \
	"$root/cli/templates/hot-host.c" window.c -rdynamic -pthread -ldl -o host
printf '%s/first.so\n' "$dir" >current
echo '300 200' >size
HOT_TEST_DIR="$dir" SWAN_SIZE_FILE="$dir/size" sh -c 'HOT_PID=$$ exec ./host "$1" demo' sh "$dir/current" >actual
cat >expected <<'EOF'
1:11
hot-test 0 of 0 1 kept size
cleanup 2
cleanup 1
2:11
named 0 of 0 1 kept size
cleanup 4
cleanup 2
4:11
named 0 of 500 1 kept size
cleanup 3
cleanup 4
3:11
wide 400 of 500 1 own size
cleanup 3
EOF
diff -u expected actual

echo 'hot reload: fresh state, module cleanup, failed load recovery, new windows and normal main work'
