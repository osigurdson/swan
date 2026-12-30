#!/bin/sh
# Optional live test of max_fps: counts the frames an always-changing app draws
# in a private compositor with a 60 Hz output. Requires sway.
set -eu
root=$PWD
dir=$(mktemp -d)
cleanup() {
	if [ -n "${app:-}" ]; then kill "$app" 2>/dev/null || :; fi
	if [ -n "${server:-}" ]; then kill "$server" 2>/dev/null || :; fi
	rm -rf "$dir"
}
trap cleanup EXIT
cd "$dir"
echo "$root" >.swan-local
unset SWAN_SHOT SWAN_SHOT_SCALE SWAN_THEME
cat >pace.c <<'END'
#define _POSIX_C_SOURCE 200809L
#include "swan.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
struct pace {
    int ticks, frames;
    double start;
};
static bool tick(sw_io *io, void *data) {
    (void)io;
    ((struct pace *)data)->ticks++;
    return true;
}
static void start(sw_io *io, void *data) {
    (void)data;
    sw_io_every(io, 5, tick);
}
static void draw(sw_ui *ui, void *data) {
    struct pace *p = data;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    double now = (double)t.tv_sec + (double)t.tv_nsec / 1e9;
    char text[16];
    snprintf(text, sizeof text, "%d", p->ticks);
    sw_label(ui, text);
    /* Let the window settle, then count two seconds. */
    if (++p->frames == 20)
        p->start = now;
    if (p->frames > 20 && now - p->start >= 2) {
        printf("%.0f\n", (p->frames - 20) / (now - p->start));
        fflush(stdout);
        exit(0);
    }
}
int main(int argc, char **argv) {
    struct pace pace = { 0 };
    return sw_run(&(sw_app){ .name = "pace",
                             .width = 200,
                             .height = 100,
                             .state = &pace,
                             .draw = draw,
                             .start = start,
                             .max_fps = argc > 1 ? atoi(argv[1]) : 0 });
}
END
"$root/cli/swan" build pace
unset DISPLAY WAYLAND_DISPLAY SWAYSOCK
export HOME="$dir" XDG_STATE_HOME="$dir/state" # not the desktop's theme
export XDG_RUNTIME_DIR="$dir" WLR_BACKENDS=headless WLR_RENDERER=pixman
export WLR_LIBINPUT_NO_DEVICES=1
printf '%s\n' 'default_border none' 'output * mode 400x300@60Hz' >config
sway -c "$dir/config" >sway.log 2>&1 &
server=$!
for i in $(seq 1 100); do
	set -- "$dir"/wayland-[0-9]*
	[ ! -S "$1" ] || break
	sleep .05
done
export WAYLAND_DISPLAY=${1##*/}
[ -S "$dir/$WAYLAND_DISPLAY" ] || { cat sway.log; exit 1; }
# Arguments: max_fps, then the fewest and most frames a second to accept.
pace() {
	timeout 15 ./pace "$1" >fps &
	app=$!
	wait "$app" || { cat sway.log; exit 1; }
	app=
	fps=$(cat fps)
	echo "max_fps $1: $fps frames a second"
	if [ "$fps" -lt "$2" ] || [ "$fps" -gt "$3" ]; then exit 1; fi
}
pace 0 24 31
pace 60 48 63
pace 10 8 11
# Never faster than the display.
pace 1000 48 63
echo 'wayland-fps: ok'
