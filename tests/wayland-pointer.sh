#!/bin/sh
# Optional live test of sw_s.pointer on a shader, and sw_key_held: a virtual pointer drags,
# scrolls and clicks a shader in a private compositor, and a virtual keyboard
# types at it. Requires sway, slangc and Vulkan.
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
unset SWAN_SHOT SWAN_SHOT_SCALE SWAN_THEME SWAN_SHADER_PRESENT
cat >pad.c <<'END'
#include "swan.h"
#include <stdio.h>
struct view {
    float x;
};
SW_SHADER(pad,
    float4 main(SwanFragment f, view v) { return float4(lerp(f.primary, f.accent, v.x), 1);
    }
);
/* Totals, so the result doesn't depend on how events fall into frames. */
struct totals {
    float dx, dy, wheel;
    int clicks, presses;
};
static void draw(sw_ui *ui, void *data) {
    struct totals *t = data;
    struct view view = { 0.5f };
    sw_pointer p;
    sw_shader(ui, pad, &view, sw_s.w_px(100), sw_s.h_px(100), sw_s.pointer(&p));
    t->dx += p.dx;
    t->dy += p.dy;
    t->wheel += p.wheel_y;
    t->clicks += p.clicked;
    if (sw_btn(ui, "Press", sw_s.w_px(100)))
        t->presses++;
    printf("at %g,%g of %gx%g over %d down %d; drag %g,%g wheel %g clicks %d "
           "presses %d\n",
           p.x, p.y, p.w, p.h, p.over, p.down, t->dx, t->dy, t->wheel,
           t->clicks, t->presses);
    fflush(stdout);
}
int main(void) {
    struct totals totals = { 0 };
    sw_app app = { .name = "pad", .draw = draw, .state = &totals };
    return sw_run(&app);
}
END
"$root/cli/swan" build pad
# shellcheck disable=SC2046
${CC:-cc} -std=c11 -O1 -Wno-deprecated-declarations -o vp "$root/tests/virtual-pointer.c" $(pkg-config --cflags --libs wayland-client xkbcommon)
unset DISPLAY WAYLAND_DISPLAY SWAYSOCK
export HOME="$dir" XDG_STATE_HOME="$dir/state" # not the desktop's theme
export XDG_RUNTIME_DIR="$dir" WLR_BACKENDS=headless WLR_RENDERER=gles2
export WLR_LIBINPUT_NO_DEVICES=1
printf '%s\n' 'default_border none' 'output * mode 1000x500' >config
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
./pad >log 2>err &
app=$!
# Wait for the window to be on screen and laid out.
for i in $(seq 1 200); do
	if grep -q 'of 100x100' log && swaymsg -t get_tree | grep -q '"app_id": "pad"'; then break; fi
	sleep .05
done
# Tiled, so the window fills the output: the pad is at 8,8 and the button
# below it at 8,116. Drag past the pad's edge, scroll, click it, then the
# button, and end over the pad.
./vp 1000 500 to 50 50 wait 60 down to 60 45 wait 60 to 200 65 wait 60 up \
	to 50 50 wheel 2 wait 60 wheel -0.5 wait 60 down up wait 60 \
	to 50 130 wait 60 down wait 60 up wait 100 to 28 18 wait 200
tail -n 3 log
kill -0 "$app" || { cat err; exit 1; }
grep -q '^at .* down 1; drag 150,15 ' log
grep -qx 'at 20,10 of 100x100 over 1 down 0; drag 150,15 wheel 1.5 clicks 1 presses 1' log
# The virtual pointer has gone, so nothing hovers.
tail -n 1 log | grep -qx 'at 20,10 of 100x100 over 0 down 0; drag 150,15 wheel 1.5 clicks 1 presses 1'
# With nothing happening, it stops drawing.
sleep .3
before=$(wc -l <log)
sleep .3
[ "$(wc -l <log)" = "$before" ]
# Keys: W is held through a tap of Left, released, then pressed again. Nothing
# clicked the window first, and W comes from the second layout.
cat >keys.c <<'END'
#include "swan.h"
#include <stdio.h>
static void draw(sw_ui *ui, void *data) {
    int *taps = data;
    taps[0] += sw_shortcut(ui, "w");
    taps[1] += sw_shortcut(ui, "left");
    printf("w %d held %d, left %d held %d\n", taps[0], sw_key_held(ui, "w"),
           taps[1], sw_key_held(ui, "left"));
    fflush(stdout);
}
int main(void) {
    int taps[2] = { 0 };
    return sw_run(&(sw_app){ .name = "keys", .draw = draw, .state = taps });
}
END
"$root/cli/swan" build keys
kill "$app"
wait "$app" 2>/dev/null || :
./keys >log 2>err &
app=$!
for i in $(seq 1 200); do
	if swaymsg -t get_tree | grep -q '"app_id": "keys"'; then break; fi
	sleep .05
done
# Held longer than the repeat delay, which must not count as more presses.
./vp 1000 500 wait 300 press 17 wait 900 press 105 release 105 wait 100 \
	release 17 wait 100 press 17 wait 100
sort -u log
grep -qx 'w 1 held 1, left 0 held 0' log
grep -qx 'w 1 held 1, left 1 held 0' log
grep -qx 'w 1 held 0, left 1 held 0' log
grep -qx 'w 2 held 1, left 1 held 0' log
# The keyboard has gone with W still down, so it is let go.
tail -n 1 log | grep -qx 'w 2 held 0, left 1 held 0'
echo 'wayland-pointer: ok'
