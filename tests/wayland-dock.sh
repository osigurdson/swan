#!/bin/sh
# Optional live test of sw_dock in a private sway with two monitors: where docks
# are, the space they reserve, monitors that come and go, and who gets the mouse
# and the keyboard. Requires sway, grim and python3.
set -eu
root=$PWD
dir=$(mktemp -d)
cleanup() {
	for p in ${dock:-} ${behind:-} ${server:-}; do kill "$p" 2>/dev/null || :; done
	exec 3>&- 2>/dev/null || :
	rm -rf "$dir"
}
trap cleanup EXIT
cd "$dir"
echo "$root" >.swan-local
unset SWAN_SHOT SWAN_SHOT_SCALE SWAN_THEME SWAN_MONITOR
cat >dock.c <<'END'
#include "swan.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* dock PLACE WHAT WIDTH HEIGHT. It moves to the place that it reads. */
struct dock {
    int place;
    const char *what;
    char line[8], text[32];
    int clicks;
    sw_io *io;
};
static bool told(sw_io *io, void *data, ptrdiff_t n) {
    struct dock *d = data;
    if (n <= 0)
        return false;
    d->line[n] = 0;
    sw_dock(io, atoi(d->line));
    sw_io_read(io, 0, d->line, sizeof d->line - 1, told);
    return false;
}
static void start(sw_io *io, void *data) {
    struct dock *d = data;
    sw_dock(io, d->place);
    sw_io_read(io, 0, d->line, sizeof d->line - 1, told);
}
static void draw(sw_ui *ui, void *data) {
    struct dock *d = data;
    sw_pointer p;
    if (!strcmp(d->what, "field")) {
        sw_input(ui, d->text, sizeof d->text, sw_s.w_px(100));
        if (*d->text)
            printf("typed %s\n", d->text);
    } else if (!strcmp(d->what, "wrap")) {
        /* 100 px of it for each 400 px of width, wrapped. */
        sw_rect r = sw_window_rect(ui);
        sw_space(ui, 10, r.w < 700 ? 60 : 30);
    } else {
        sw_div(ui, sw_s.w_px(100), sw_s.h_px(20), sw_s.rounded.full,
               sw_s.bg.primary, sw_s.pointer(&p)) {
        }
        if (p.clicked)
            printf("dock click\n");
    }
    fflush(stdout);
}
int main(int argc, char **argv) {
    struct dock d = { .place = atoi(argv[1]), .what = argv[2] };
    (void)argc;
    return sw_run(
        &(sw_app){ .name = "dock",
                   .start = start,
                   .draw = draw,
                   .state = &d,
                   .width = atoi(argv[3]),
                   .height = atoi(argv[4]),
                   .style = !strcmp(d.what, "pill")
                                ? SW_STYLE(sw_s.p_px(10), sw_s.bg.transparent)
                                : sw_s.p_px(10) });
}
END
cat >behind.c <<'END'
#include "swan.h"
#include <stdio.h>
static void draw(sw_ui *ui, void *data) {
    sw_pointer p;
    (void)data;
    sw_div(ui, sw_s.pointer(&p), sw_s.flex_1) {
    }
    if (p.clicked)
        printf("behind click\n");
    if (sw_shortcut(ui, "k"))
        printf("behind key\n");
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
"$root/cli/swan" build --debug dock
"$root/cli/swan" build behind
# shellcheck disable=SC2046
${CC:-cc} -std=c11 -O1 -Wno-deprecated-declarations -o vp "$root/tests/virtual-pointer.c" $(pkg-config --cflags --libs wayland-client xkbcommon)
# The dock's monitor, place and size, and what windows have there. sway doesn't
# tell of docks, so look for one on its empty screens.
cat >where.py <<'END'
import json, subprocess
def run(*args):
    return subprocess.run(args, capture_output=True).stdout
def get(what):
    return json.loads(run("swaymsg", "-r", "-t", what))
free = {w["output"]: w["rect"] for w in get("get_workspaces")}
shape = lambda x, y, w, h: f"{w:g}x{h:g}+{x:g}+{y:g}"
found = []
for o in get("get_outputs"):
    if not o["active"]:
        continue
    head, size, most, pixels = run("grim", "-t", "ppm", "-o", o["name"], "-").split(b"\n", 3)
    w, h = map(int, size.split())
    rows = [pixels[y * w * 3:(y + 1) * w * 3] for y in range(h)]
    ys = [y for y in range(h) if any(rows[y])]
    if not ys:
        continue
    row = rows[ys[len(ys) // 2]]
    xs = [x for x in range(w) if any(row[3 * x:3 * x + 3])]
    s, f, r = o["scale"], free[o["name"]], o["rect"]
    found.append(o["name"][-1] + " " +
                 shape(xs[0] / s, ys[0] / s, (xs[-1] + 1 - xs[0]) / s, (ys[-1] + 1 - ys[0]) / s) + " " +
                 shape(f["x"] - r["x"], f["y"] - r["y"], f["width"], f["height"]))
print("\n".join(found) or "none")
END
unset DISPLAY WAYLAND_DISPLAY SWAYSOCK
export HOME="$dir" XDG_STATE_HOME="$dir/state" # not the desktop's theme
export XDG_RUNTIME_DIR="$dir" WLR_BACKENDS=headless WLR_RENDERER=pixman
export KEYBOARD_LAYOUT=us WLR_LIBINPUT_NO_DEVICES=1 WLR_HEADLESS_OUTPUTS=2 ASAN_OPTIONS=detect_leaks=0
printf '%s\n' 'default_border none' 'output * mode 800x600' \
	'output HEADLESS-1 position 0 0' 'output HEADLESS-2 position 800 0' \
	'workspace 1 output HEADLESS-1' 'workspace 2 output HEADLESS-2' \
	'exec swaymsg workspace 2, workspace 1' >config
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
sleep .3
mkfifo in
behind=

fail() { echo "wayland-dock: $1"; cat log err; exit 1; }
# expect WHAT WHERE: "MONITOR SIZE+PLACE FREE", or none
expect() {
	for i in $(seq 1 60); do
		got=$(python3 where.py)
		[ "$got" != "$2" ] || return 0
		sleep .05
	done
	fail "$1: expected '$2', got '$got'"
}
said() {
	for i in $(seq 1 40); do
		if grep -qx "$1" log; then : >log; return; fi
		sleep .05
	done
	fail "expected '$1'"
}
open() {
	: >log
	./dock "$1" "${2:-box}" "${3:-0}" "${4:-0}" <in >>log 2>>err &
	dock=$!
	exec 3>in
}
close() {
	kill "$dock"
	wait "$dock" 2>/dev/null || :
	dock=
	exec 3>&-
	[ -n "$behind" ] || expect 'after it' none
}
: >err

# Without Wayland, a picture of a whole edge has a width to go by.
SWAN_SHOT=bar.png ./dock 1 box 0 0 </dev/null 2>>err || fail 'no picture'
[ "$(od -An -tu1 -j18 -N2 bar.png | tr -s ' ')" = ' 5 0' ] || fail 'a picture is not 1280 wide'

# Each place. The content is 120x40 with its padding, and only edges reserve.
export SWAN_MONITOR=HEADLESS-2
open 1; expect top '2 800x40+0+0 800x560+0+40'
# Moved while it runs.
echo 2 >&3; expect bottom '2 800x40+0+560 800x560+0+0'
echo 3 >&3; expect left '2 120x600+0+0 680x600+120+0'
echo 4 >&3; expect right '2 120x600+680+0 680x600+0+0'
echo 5 >&3; expect 'top left' '2 120x40+0+0 800x600+0+0'
echo 6 >&3; expect 'top right' '2 120x40+680+0 800x600+0+0'
echo 7 >&3; expect 'bottom left' '2 120x40+0+560 800x600+0+0'
echo 8 >&3; expect 'bottom right' '2 120x40+680+560 800x600+0+0'
echo 9 >&3; sleep .2; expect 'nowhere' '2 120x40+680+560 800x600+0+0'
grep -q 'sw_dock: 9 is no place' err || fail 'a wrong place is not reported'
close
open 1 box 300 0; expect 'short bar' '2 300x40+250+0 800x560+0+40'; close
open 6 box 200 300; expect 'corner with a size' '2 200x300+600+0 800x600+0+0'; close
echo 'wayland-dock: places ok'

# Another resolution, which can change how thick it is, and another scale.
open 1 wrap; expect 'wide' '2 800x50+0+0 800x550+0+50'
swaymsg -q output HEADLESS-2 mode 600x600; expect 'narrower' '2 600x80+0+0 600x520+0+80'
swaymsg -q output HEADLESS-2 mode 800x600; expect 'wide again' '2 800x50+0+0 800x550+0+50'
swaymsg -q output HEADLESS-2 scale 2; expect 'scaled' '2 400x80+0+0 400x220+0+80'
swaymsg -q output HEADLESS-2 scale 1; expect 'not scaled' '2 800x50+0+0 800x550+0+50'

# Its monitor goes and comes back.
for i in 1 2 3; do
	swaymsg -q output HEADLESS-2 disable; expect 'unplugged' none
	sleep .3
	swaymsg -q output HEADLESS-2 enable; expect 'plugged in' '2 800x50+0+0 800x550+0+50'
done
close
unset SWAN_MONITOR
open 6
expect 'any monitor' '1 120x40+680+0 800x600+0+0'
swaymsg -q output HEADLESS-1 disable; expect 'moved' '2 120x40+680+0 800x600+0+0'
swaymsg -q output HEADLESS-2 disable; expect 'none left' none
sleep .5
kill -0 "$dock" || fail 'it quit without a monitor'
swaymsg -q output HEADLESS-1 enable; expect 'back' '1 120x40+680+0 800x600+0+0'
close
swaymsg -q output HEADLESS-2 enable
SWAN_MONITOR=DP-9 ; export SWAN_MONITOR
open 1; sleep .4; expect 'a monitor that is not there' none
grep -qx 'swan: waiting for SWAN_MONITOR=DP-9' err || fail 'waiting is not reported'
close
echo 'wayland-dock: monitors ok'

# The mouse and the keyboard. The screen is 1600 wide with both.
export SWAN_MONITOR=HEADLESS-1
swaymsg -q workspace 1
./behind >>log 2>>err &
behind=$!
for i in $(seq 1 60); do
	if swaymsg -t get_tree | grep -q '"app_id": "behind"'; then break; fi
	sleep .05
done
click() { ./vp 1600 600 to "$1" "$2" wait 60 down up wait 60; }
open 1; sleep .4
click 400 300; said 'behind click'
click 50 20; said 'dock click'
./vp 1600 600 to 50 20 wait 60 tap 37 wait 60; said 'behind key'
close
# The pill is at 690,10 and 100x20, in a window of 120x40 or 300x200.
for size in '0 0' '300 200'; do
	# shellcheck disable=SC2086
	open 6 pill $size
	sleep .4
	left=690
	[ "$size" = '0 0' ] || left=510
	click $((left + 1)) 20; said 'dock click'
	click $((left + 98)) 20; said 'dock click'
	click $((left + 50)) 10; said 'dock click'
	click $((left + 50)) 9; said 'behind click'
	click $((left - 1)) 20; said 'behind click'
	click $((left + 100)) 20; said 'behind click'
	click "$left" 10; said 'behind click'
	click $((left + 99)) 29; said 'behind click'
	click $((left + 50)) 30; said 'behind click'
	close
done
open 1 field; sleep .4
click 50 28; ./vp 1600 600 to 50 28 wait 60 down up wait 60 tap 37 wait 60; said 'typed k'
close
if grep -v '^swan: \(waiting for\|sw_dock: 9\)' err; then exit 1; fi
echo 'wayland-dock: ok'
