#!/bin/sh
# Optional live test: shaders that are scrolled, clipped, covered and see-through
# look the same on their own surfaces as when copied into the window. Requires
# sway, slangc and Vulkan. KEEP=DIR keeps the pictures.
set -eu
root=$PWD
dir=$(mktemp -d)
cleanup() {
	if [ -n "${app:-}" ]; then kill "$app" 2>/dev/null || :; fi
	if [ -n "${server:-}" ]; then kill "$server" 2>/dev/null || :; fi
	if [ -n "${KEEP:-}" ]; then cp "$dir"/*.png "$KEEP"; fi
	rm -rf "$dir"
}
trap cleanup EXIT
cd "$dir"
echo "$root" >.swan-local
unset SWAN_SHOT SWAN_SHOT_SCALE SWAN_THEME SWAN_SHADER_PRESENT
cat >layers.c <<'END'
#include "swan.h"
#include <stdio.h>
/* Smooth, so the comparison forgives a pixel of rounding at 1.5x. */
SW_SHADER(tall,
    float4 main(SwanFragment f) {
        return float4(lerp(f.primary, f.theme.error, f.uv.y), 0.3 + 0.7 * f.uv.x);
    }
);
SW_SHADER(under,
    float4 main(SwanFragment f) { return float4(lerp(f.accent, f.primary, f.uv.x), 1); }
);
SW_SHADER(mixed,
    float4 main(SwanFragment f) { return float4(f.primary, 0.5); }
);
static void draw(sw_ui *ui, void *data) {
    (void)data;
    /* Behind a panel and text. */
    sw_shader_at(ui, under, 0, sw_s.w(60), sw_s.h(20));
    sw_space(ui, 0, 0);
    sw_fill(ui, (sw_rect){ 20, -60, 120, 40 }, 12, sw_c.base_200);
    sw_text(ui, 30, -50, "On top", sw_c.base_content);
    /* A see-through one, laid over both. */
    sw_div(ui, sw_s.absolute, sw_s.left_px(120), sw_s.top_px(20), sw_s.p(2),
           sw_s.bg.base_100, sw_s.bg_opacity(50), sw_s.rounded.lg)
        sw_label(ui, "Glass");
    /* Scrolled, on a rounded card, partly out of view. */
    sw_div(ui, sw_s.w(60), sw_s.h(40), sw_s.p(2), sw_s.bg.base_200,
           sw_s.rounded.lg, sw_s.overflow_y_auto) {
        sw_shader_at(ui, tall, 0, sw_s.w(40), sw_s.h(50));
        sw_label(ui, "Between");
        sw_shader_at(ui, tall, 0, sw_s.w(40), sw_s.h(50));
    }
    /* Rounded, on the window and filling a card that is as round. */
    sw_div(ui, sw_s.flex_row) {
        sw_shader_at(ui, under, 0, sw_s.w(30), sw_s.h(20), sw_s.rounded.xl);
        sw_div(ui, sw_s.bg.base_300, sw_s.rounded.xl)
            sw_shader_at(ui, under, 0, sw_s.w(30), sw_s.h(20), sw_s.rounded.xl);
    }
#ifdef MIXED
    /* See-through over two colours: only a copy gets this right. */
    sw_space(ui, 80, 20);
    sw_fill(ui, (sw_rect){ 0, 0, 40, 60 }, 0, sw_c.error);
    sw_shader_at(ui, mixed, 0, sw_s.w(20), sw_s.h(5));
#else
    (void)sw_shader_mixed_draw;
#endif
}
int main(void) {
    return sw_run(&(sw_app){
        .name = "layers",
        .draw = draw,
#ifdef CLEAR
        .style = sw_s.bg.transparent,
#endif
    });
}
END
"$root/cli/swan" build layers
sed 's/^#include "swan.h"/#define MIXED\n&/' layers.c >mixed.c
"$root/cli/swan" build mixed
sed 's/^#include "swan.h"/#define CLEAR\n&/' layers.c >clear.c
"$root/cli/swan" build clear
# shellcheck disable=SC2046
${CC:-cc} -std=c11 -O1 -Wno-deprecated-declarations -o vp "$root/tests/virtual-pointer.c" $(pkg-config --cflags --libs wayland-client xkbcommon)
unset DISPLAY WAYLAND_DISPLAY SWAYSOCK
export HOME="$dir" XDG_STATE_HOME="$dir/state" # not the desktop's theme
export XDG_RUNTIME_DIR="$dir" WLR_BACKENDS=headless WLR_RENDERER=gles2
export WLR_LIBINPUT_NO_DEVICES=1
printf '%s\n' 'default_border none' 'output * mode 900x900 scale 1' 'seat * hide_cursor 1' >config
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

# show APP MODE NAME: pictures at the top, scrolled down, and back up.
show() {
	SWAN_DEBUG=1 SWAN_SHADER_PRESENT=$2 "./$1" >"$3.log" 2>&1 &
	app=$!
	for i in $(seq 1 200); do
		if swaymsg -t get_tree | grep -q "\"app_id\": \"layers\""; then break; fi
		sleep .05
	done
	sleep .4
	grim "$3-0.png"
	# The first shader leaves the view and the second enters it.
	./vp 900 900 to 100 170 wait 60 wheel 9 wait 60 wheel 9 wait 150
	grim "$3-1.png"
	./vp 900 900 to 100 170 wait 60 wheel -13 wait 150
	grim "$3-2.png"
	kill -0 "$app" || { cat "$3.log"; exit 1; }
	swaymsg -q '[app_id="layers"] kill'
	wait "$app"
	app=
}
same() {
	for i in 0 1 2; do
		differ=$(magick compare -metric AE -fuzz 2% "$1-$i.png" "$2-$i.png" null: 2>&1 | cut -d' ' -f1) || :
		echo "$2, picture $i: $differ pixels differ"
		[ "$differ" -le "$3" ] || exit 1
	done
}
for scale in 1 1.5; do
	swaymsg -q "output * scale $scale"
	show layers canvas "canvas-$scale"
	show layers auto "auto-$scale"
	show layers transfer "transfer-$scale"
	# Rounding at a fractional scale may move an edge by a pixel.
	[ $scale = 1 ] && allow=0 || allow=300
	same "canvas-$scale" "auto-$scale" $allow
	same "canvas-$scale" "transfer-$scale" $allow
	for mode in auto transfer; do
		grep -q 'Wayland swapchain' "$mode-$scale.log"
		if grep 'copying shader' "$mode-$scale.log"; then exit 1; fi
	done
done
# The corners are round: the pixel in the corner of the shader is the window's.
# It starts below the first shader and the card, 80 and 160 high, and three gaps.
colour() { magick "auto-1-0.png" -format "%[pixel:p{$1}]" info:; }
top=$((8 + 80 + 8 + 160 + 8))
[ "$(colour "9,$((top + 1))")" = "$(colour 2,2)" ]
[ "$(colour "9,$((top + 40))")" != "$(colour 2,2)" ]
# In a transparent window only those on something solid have a surface, and none
# of the others may show in a corner or while it is scrolled out of view.
swaymsg -q 'output * scale 1'
show clear canvas clear-canvas
show clear auto clear
same clear-canvas clear 0
grep -q 'Wayland swapchain' clear.log
grep -q 'copying shader under' clear.log
clear_colour() { magick "clear-0.png" -format "%[pixel:p{$1}]" info:; }
[ "$(clear_colour "0,0")" = "$(clear_colour "899,899")" ]
[ "$(clear_colour "0,0")" != "$(colour 0,0)" ]
[ "$(clear_colour "9,$((top + 1))")" = "$(clear_colour 0,0)" ]
# The pictures do show it scrolling.
if magick compare -metric AE auto-1-0.png auto-1-1.png null: 2>/dev/null; then exit 1; fi
show mixed canvas mixed-canvas
show mixed auto mixed
same mixed-canvas mixed 0
grep -q 'copying shader mixed' mixed.log
echo 'wayland-layers: ok'
