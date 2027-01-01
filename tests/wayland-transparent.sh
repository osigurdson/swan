#!/bin/sh
# Optional live test of a transparent window, in a private sway: a clock with a
# menu is over a window that fills the screen, and both say what the mouse does
# to them. It must reach the clock on its shapes and nowhere else. Requires sway.
set -eu
root=$PWD
dir=$(mktemp -d)
cleanup() {
	for p in ${front:-} ${behind:-} ${server:-}; do kill "$p" 2>/dev/null || :; done
	rm -rf "$dir"
}
trap cleanup EXIT
cd "$dir"
echo "$root" >.swan-local
unset SWAN_SHOT SWAN_SHOT_SCALE SWAN_THEME
cat >front.c <<'END'
#include "swan.h"
#include <stdio.h>
#include <string.h>
/* As the user's clock: only the pill, the bridge and the menu ask for the
 * mouse. The menu is there "never", "always" or as the mouse is on them. */
struct clock {
    const char *when;
    bool open, over;
};
static bool told(const char *what, const sw_pointer *p, int x, int y) {
    x += (int)p->x;
    y += (int)p->y;
    if (p->clicked)
        printf("front click %d,%d %s\n", x, y, what);
    if (p->wheel_y != 0)
        printf("front wheel %d,%d %s\n", x, y, what);
    return p->over;
}
static void draw(sw_ui *ui, void *data) {
    struct clock *c = data;
    sw_pointer pill, bridge = { 0 }, menu = { 0 };
    sw_div(ui, sw_s.items.end, sw_s.gap(0)) {
        sw_div(ui, sw_s.pointer(&pill), sw_s.rounded.full, sw_s.p(0)) {
            sw_space(ui, 91, 27);
            sw_clip(ui, (sw_rect){ 0, 0, 91, 27 }, 13)
                sw_fill_argb(ui, (sw_rect){ 0, 0, 91, 27 }, 0, 0xb3404040);
            sw_text(ui, 20, 5, "12:30", sw_c.base_content);
        }
        if (c->open) {
            sw_div(ui, sw_s.pointer(&bridge), sw_s.w_px(186), sw_s.h_px(4)) {
            }
            sw_div(ui, sw_s.pointer(&menu), sw_s.bg.base_200,
                   sw_s.bg_opacity(92), sw_s.rounded.xl, sw_s.w_px(186),
                   sw_s.h_px(60))
                sw_label(ui, "Menu");
        }
    }
    bool over = told("pill", &pill, 103, 8) | told("bridge", &bridge, 8, 35) |
                told("menu", &menu, 8, 39);
    if (over != c->over)
        printf(over ? "front over\n" : "front left\n");
    c->over = over;
    if (!strcmp(c->when, "over"))
        c->open = over;
    fflush(stdout);
}
#ifdef REOPEN
/* Take the window down and open it again, as when a monitor goes and comes
 * back. Nothing it draws changes. */
static struct window *shown;
static bool reopen(sw_io *io, void *data) {
    static bool done;
    (void)io;
    (void)data;
    if (done)
        return false;
    done = true;
    close_window(shown);
    open_window(shown);
    printf("reopened\n");
    fflush(stdout);
    return false;
}
static void draw_once(sw_ui *ui, void *data) {
    if (!shown) {
        shown = (struct window *)((char *)ui - offsetof(struct window, ui));
        sw_io_every(&shown->run->app_io, 400, reopen);
    }
    draw(ui, data);
}
#define DRAW draw_once
#else
#define DRAW draw
#endif
int main(int argc, char **argv) {
    struct clock c = { .when = argc > 1 ? argv[1] : "never" };
    c.open = !strcmp(c.when, "always");
    return sw_run(&(sw_app){ .name = "front",
                             .width = 202,
                             .height = 120,
                             .draw = DRAW,
                             .state = &c,
                             .style = sw_s.bg.transparent });
}
END
cat >behind.c <<'END'
#include "swan.h"
#include <stdio.h>
static void draw(sw_ui *ui, void *data) {
    static bool over;
    sw_pointer p;
    (void)data;
    sw_div(ui, sw_s.pointer(&p), sw_s.bg.primary, sw_s.flex_1) {
    }
    /* In the clock's own pixels: it is at 200,50. */
    int x = (int)p.x - 200, y = (int)p.y - 50;
    if (p.clicked)
        printf("behind click %d,%d\n", x, y);
    if (p.wheel_y != 0)
        printf("behind wheel %d,%d\n", x, y);
    if (p.over != over)
        printf(p.over ? "behind over\n" : "behind left\n");
    over = p.over;
    fflush(stdout);
}
int main(void) {
    return sw_run(&(sw_app){ .name = "behind",
                             .width = 90,
                             .height = 60,
                             .draw = draw,
                             .style = sw_s.p(0) });
}
END
"$root/cli/swan" build front
"$root/cli/swan" build behind
# The same app with all of swan in it, to reach what apps can't.
make -s -C "$root" --no-print-directory release-dist
printf '#include "%s"\n' "$root/src/swan-all.c" front.c >reopen.c
# shellcheck disable=SC2046
${CC:-cc} -std=c11 -O1 -DREOPEN -I. -I"$root/include" -I"$root/src/core" -I"$root/.build/generated" \
	-I"$root/third_party/stb" -I"$root/third_party/liburing" -isystem "$root/third_party/liburing/include" -o reopen reopen.c $(pkg-config --cflags --libs wayland-client xkbcommon) -lm
# shellcheck disable=SC2046
${CC:-cc} -std=c11 -O1 -Wno-deprecated-declarations -o vp "$root/tests/virtual-pointer.c" $(pkg-config --cflags --libs wayland-client xkbcommon)
unset DISPLAY WAYLAND_DISPLAY SWAYSOCK
export HOME="$dir" XDG_STATE_HOME="$dir/state" # not the desktop's theme
export XDG_RUNTIME_DIR="$dir" WLR_BACKENDS=headless WLR_RENDERER=pixman
export WLR_LIBINPUT_NO_DEVICES=1
printf '%s\n' 'default_border none' 'default_floating_border none' \
	'output * mode 900x600 scale 1' \
	'for_window [app_id="front"] floating enable, move absolute position 200 50' >config
sway -c "$dir/config" >sway.log 2>&1 &
server=$!
for i in $(seq 1 100); do
	set -- "$dir"/wayland-[0-9]*
	[ ! -S "$1" ] || break
	sleep .05
done
export WAYLAND_DISPLAY=${1##*/}
[ -S "$dir/$WAYLAND_DISPLAY" ] || { cat sway.log; exit 1; }
set -- "$dir"/sway-ipc.*.sock
export SWAYSOCK="$1"

wait_for() {
	for i in $(seq 1 100); do
		if swaymsg -t get_tree | grep -q "\"app_id\": \"$1\""; then return; fi
		sleep .05
	done
	echo "wayland-transparent: $1 didn't open"; cat err sway.log; exit 1
}
# probe WIDTH HEIGHT WHERE X Y ...: move to the middle of each pixel of the
# clock's window, click and turn the wheel. WHERE is what must get them all:
# behind, pill, bridge or menu. The last must be outside the clock with or without
# its menu, as the next one starts there. Positions go in tenths, on a screen of this size.
probe() {
	width=$1 height=$2 at=
	shift 2
	moves=
	while [ $# -gt 0 ]; do
		x=$((200 + $2)) y=$((50 + $3))
		moves="$moves to ${x}5 ${y}5 wait 70 down up wait 70 wheel 1 wait 70"
		who=front
		[ "$1" != behind ] || who=behind
		what=" $1"
		[ "$1" != behind ] || what=
		# Whoever had the mouse is told that it left, before or after.
		if [ "$at" != "$who" ]; then
			[ -z "$at" ] || echo "$at left"
			echo "$who over"
		fi
		at=$who
		echo "$who click $2,$3$what"
		echo "$who wheel $2,$3$what"
		shift 3
	done >expected
	echo "$at left" >>expected # the virtual pointer goes away
	# shellcheck disable=SC2086
	./vp "${width}0" "${height}0" $moves
	sleep .1
	# Two programs write this, so the order of what is left and what is
	# entered isn't certain. Everything else is.
	grep -v ' left$' log >got
	grep -v ' left$' expected >want
	if ! diff want got || [ "$(grep -c ' left$' log)" != "$(grep -c ' left$' expected)" ]; then
		echo "wayland-transparent: the mouse went elsewhere"
		cat log err
		exit 1
	fi
	: >log
}
open_front() {
	"./${2:-front}" "$1" >>log 2>>err &
	front=$!
	wait_for front
	sleep .3
}
close_front() {
	kill "$front"
	wait "$front" 2>/dev/null || :
	front=
}

for scale in 1 1.5; do
	swaymsg -q "output * scale $scale"
	[ $scale = 1 ] && size='900 600' || size='600 400'
	: >log
	WAYLAND_DEBUG=1 ./behind >>log 2>debug &
	behind=$!
	wait_for behind

	# The pill: 91 x 27 at 103,8. Each side, inside and one pixel out, the
	# corners beside its round ends, and the window's padding and empty space.
	open_front never
	# shellcheck disable=SC2086
	probe $size behind 102 21 pill 103 21 pill 193 21 behind 194 21 \
		behind 150 7 pill 150 8 pill 150 34 behind 150 35 \
		behind 110 8 pill 114 8 pill 182 8 behind 186 8 \
		behind 110 34 pill 114 34 pill 182 34 behind 186 34 \
		behind 103 8 behind 193 34 behind 60 21 behind 100 60 \
		behind 0 0 behind 201 119
	close_front

	# With the menu: 186 x 60 at 8,39, and the bridge above it.
	open_front always
	# shellcheck disable=SC2086
	probe $size behind 60 21 behind 60 34 bridge 60 35 bridge 8 38 behind 7 37 \
		bridge 193 36 behind 194 36 behind 102 21 pill 103 21 behind 104 9 \
		behind 8 39 menu 100 39 menu 8 60 behind 7 60 menu 193 60 \
		behind 194 60 menu 100 98 behind 100 99 behind 8 98 behind 193 98
	close_front

	# In a window that was closed and opened again, it is the same.
	open_front always reopen
	for i in $(seq 1 60); do
		if grep -q reopened log; then break; fi
		sleep .05
	done
	wait_for front
	sleep .3
	grep -qx reopened log || { echo 'wayland-transparent: it did not reopen'; exit 1; }
	: >log
	# shellcheck disable=SC2086
	probe $size behind 60 21 pill 103 21 behind 104 9 bridge 60 35 \
		behind 8 39 menu 100 39 behind 7 60 menu 193 60 behind 194 60 \
		behind 100 99 behind 0 0
	close_front

	# Opened by the mouse. It stays open across the bridge, and closes when
	# the mouse is beside the pill. Then all of its area is free again.
	open_front over
	# shellcheck disable=SC2086
	probe $size behind 100 60 pill 150 20 bridge 150 36 menu 150 60 \
		behind 60 21 behind 100 60 behind 60 36 behind 150 36 pill 150 20 \
		menu 30 60 behind 194 60 behind 30 60 behind 0 0
	close_front
	kill "$behind"
	wait "$behind" 2>/dev/null || :
	behind=
	# An ordinary window says nothing about where it takes the mouse.
	grep -q 'commit()' debug
	if grep set_input_region debug; then exit 1; fi
	echo "wayland-transparent: scale $scale ok"
done
echo 'wayland-transparent: ok'
