#!/bin/sh
# Optional live test of max_width and max_height, in a private sway: an app that
# is smaller than its tile must be in the middle of it, take the mouse there and
# nowhere else, and store no larger picture. Requires sway, grim, ImageMagick,
# slangc and Vulkan.
set -eu
root=$PWD
dir=$(mktemp -d)
cleanup() {
	for p in ${app:-} ${behind:-} ${server:-}; do kill "$p" 2>/dev/null || :; done
	rm -rf "$dir"
}
trap cleanup EXIT
cd "$dir"
echo "$root" >.swan-local
unset SWAN_SHOT SWAN_SHOT_SCALE SWAN_THEME SWAN_SHADER_PRESENT SWAN_SIZE_FILE
cat >limited.c <<'END'
#include "swan.h"
#include <stdio.h>
#include <string.h>
SW_SHADER(red, float4 main(SwanFragment f) { return float4(1, 0, 0, 1); });
static void draw(sw_ui *ui, void *data) {
    static char text[32], told[32];
    static sw_rect was;
    sw_pointer p;
    (void)data;
    sw_div(ui, sw_s.pointer(&p), sw_s.flex_1, sw_s.p(4), sw_s.bg.primary) {
        sw_shader(ui, red, sw_s.w_px(40), sw_s.h_px(40));
        sw_input(ui, text, sizeof text, sw_s.w(20), sw_s.autofocus);
    }
    sw_rect now = sw_window_rect(ui);
    if (now.w != was.w || now.h != was.h)
        printf("size %d %d\n", (int)now.w, (int)now.h);
    was = now;
    if (p.clicked)
        printf("click %d,%d\n", (int)p.x, (int)p.y);
    if (strcmp(text, told))
        printf("text %s\n", strcpy(told, text));
    fflush(stdout);
}
int main(void) {
    return sw_run(&(sw_app){ .name = "limited",
                             .width = 200,
                             .height = 150,
                             .max_width = 300,
                             .max_height = 200,
                             .draw = draw,
                             .style = sw_s.p(0) });
}
END
cat >behind.c <<'END'
#include "swan.h"
#include <stdio.h>
static void draw(sw_ui *ui, void *data) {
    sw_pointer p;
    (void)data;
    sw_div(ui, sw_s.pointer(&p), sw_s.bg.success, sw_s.flex_1) { }
    if (p.clicked)
        printf("behind\n");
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
"$root/cli/swan" build limited
"$root/cli/swan" build behind
# shellcheck disable=SC2046
${CC:-cc} -std=c11 -O1 -Wno-deprecated-declarations -o vp "$root/tests/virtual-pointer.c" $(pkg-config --cflags --libs wayland-client xkbcommon)
unset DISPLAY WAYLAND_DISPLAY SWAYSOCK
export HOME="$dir" XDG_STATE_HOME="$dir/state" # not the desktop's theme
export XDG_RUNTIME_DIR="$dir" WLR_BACKENDS=headless WLR_RENDERER=gles2
export WLR_LIBINPUT_NO_DEVICES=1 KEYBOARD_LAYOUT=us
printf '%s\n' 'default_border none' 'default_floating_border none' \
	'output * mode 1200x900 scale 1' >config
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

fail() {
	echo "wayland-max-size: scale $scale: $1"
	cat log
	tail -n 20 err
	exit 1
}
wait_for() {
	for i in $(seq 1 100); do
		if swaymsg -t get_tree | grep -q "\"app_id\": \"$1\""; then return; fi
		sleep .05
	done
	fail "$1 didn't open"
}
# Where a colour is, as WIDTHxHEIGHT+X+Y in logical pixels.
box() {
	magick live.png -alpha off -fuzz 3% -fill black +opaque "$1" -trim \
		-format '%w %h %X %Y' info: 2>/dev/null | tr -d + |
		awk -v s="$scale" '{ printf "%gx%g+%g+%g\n", $1/s, $2/s, $3/s, $4/s }'
}
# placed WHAT WxH+X+Y: the app is there, and its shader 16 px inside. Its own
# colour is found by its corners, as the shader and the text field have others.
placed() {
	left=${2#*+} top=${left#*+} left=${left%+*}
	want="$2 40x40+$((left + 16))+$((top + 16))"
	for i in $(seq 1 40); do
		grim live.png
		got="$(box "$color") $(box red)"
		[ "$got" != "$want" ] || return 0
		sleep .05
	done
	fail "$1: it is at $got, not $want"
}
# clicks WHAT X Y ...: click the middle of each logical pixel.
clicks() {
	what=$1
	shift
	moves=
	while [ $# -gt 0 ]; do
		moves="$moves to ${1}5 ${2}5 wait 60 down up wait 60"
		shift 2
	done
	: >log
	# shellcheck disable=SC2086
	./vp "${width}0" "${height}0" $moves
	sleep .1
	grep -E '^(click|behind)' log >got || :
	diff want got || fail "$what: the mouse went elsewhere"
}
tiled() {
	[ "$(swaymsg -t get_tree | grep -c '"type": "floating_con"')" = 0 ] ||
		fail 'it floats'
}

for scale in 1 1.5; do
	: >log
	swaymsg -q "output * scale $scale"
	[ $scale = 1 ] && width=1200 height=900 || width=800 height=600
	x=$(((width - 300) / 2)) y=$(((height - 200) / 2))
	WAYLAND_DEBUG=1 ./behind >>log 2>debug &
	behind=$!
	wait_for behind
	sleep .2
	# An app without a maximum has one surface, and says nothing about its size.
	if grep -E 'get_subsurface|set_max_size' debug; then fail 'no maximum'; fi
	kill "$behind"
	wait "$behind" 2>/dev/null || :
	behind=

	SWAN_DEBUG=1 ./limited >>log 2>err &
	app=$!
	wait_for limited
	sleep .3
	grim live.png
	# In its corner, clear of what is inside it.
	color="#$(magick live.png -alpha off -format "%[hex:u.p{$(awk "BEGIN { print int(($x + 290) * $scale) \",\" int(($y + 190) * $scale) }")}]" info:)"
	placed alone "300x200+$x+$y"
	tiled

	printf 'click %s\n' 0,100 299,100 150,0 150,199 >want
	clicks alone $x $((y + 100)) $((x - 1)) $((y + 100)) \
		$((x + 299)) $((y + 100)) $((x + 300)) $((y + 100)) \
		$((x + 150)) $y $((x + 150)) $((y - 1)) \
		$((x + 150)) $((y + 199)) $((x + 150)) $((y + 200)) 1 1

	# H and I. The tile is what gets the keyboard, not the app's own surface.
	./vp $width $height to $((x + 40)) $((y + 80)) down up wait 200 tap 35 tap 23 wait 100
	grep -qx 'text hi' log || fail 'it takes no letters'

	# Beside another window, then in a tile that is too small, and back.
	./behind >>log 2>/dev/null &
	behind=$!
	wait_for behind
	placed beside "300x200+$(((width / 2 - 300) / 2))+$y"
	swaymsg -q '[app_id="limited"] resize set width 240 px'
	placed narrow "240x200+0+$y"
	swaymsg -q '[app_id="limited"] resize set width 360 px'
	placed wide "300x200+30+$y"
	tiled

	swaymsg -q '[app_id="limited"] fullscreen enable'
	placed fullscreen "300x200+$x+$y"
	swaymsg -q '[app_id="limited"] fullscreen disable'
	placed 'after fullscreen' "300x200+30+$y"

	# Only when the user says so does it float. Sway lets commands go past
	# the maximum, and the window behind gets what is around the app.
	swaymsg -q '[app_id="limited"] floating enable, resize set 500 400, move absolute position 100 50'
	placed floating '300x200+200+150'
	printf '%s\n' behind 'click 0,100' 'click 299,100' behind \
		behind 'click 150,0' 'click 150,199' behind >want
	clicks floating 199 250 200 250 499 250 500 250 350 149 350 150 350 349 350 350

	# Nothing that was drawn is larger than the maximum, in buffer pixels.
	awk -v w="$(awk "BEGIN { print 300 * $scale }")" -v h="$(awk "BEGIN { print 200 * $scale }")" '
		/^swan: frame/ { split($8, s, "x"); n++; if (s[1] > w || s[2] > h) { print; bad = 1 } }
		END { exit bad || !n }' err || fail 'a frame was too large'
	kill "$app" "$behind"
	wait "$app" "$behind" 2>/dev/null || :
	app= behind=
	echo "wayland-max-size: scale $scale ok"
done
echo 'wayland-max-size: ok'
