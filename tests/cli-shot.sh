#!/bin/sh
# swan agent shot: other sizes, input before the picture, and warnings about what doesn't fit.
set -eu
repo=$PWD
swan=$repo/cli/swan
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
export HOME="$dir/home" XDG_CACHE_HOME="$dir/cache"
unset SWAN_SHOT_SCALE SWAN_SHOT_TICKS SWAN_SHOT_TIME SWAN_SHOT_SIZE SWAN_SHOT_INPUT SWAN_THEME \
	XDG_CONFIG_HOME XDG_STATE_HOME
mkdir "$HOME" "$dir/proj"
cd "$dir/proj"
printf '%s\n' "$repo" >.swan-local
cat >pad.c <<'C'
#include "swan.h"
#include <stdio.h>

static char text[32];

static void draw(sw_ui *ui, void *state) {
    (void)state;
    sw_input(ui, text, sizeof text, sw_s.autofocus);
    if (sw_input_submitted(ui))
        printf("entered %s\n", text);
    sw_div(ui, sw_s.flex_row) {
        if (sw_btn(ui, "Clear", sw_s.w_px(100)))
            text[0] = 0;
        if (sw_btn(ui, "Pi", sw_s.w_px(100)))
            sw_input_insert(ui, "3.14");
    }
    if (sw_shortcut(ui, "ctrl+s"))
        printf("saved %s in %d x %d\n", text, sw_window_rect(ui).w,
               sw_window_rect(ui).h);
}

int main(void) {
    return sw_run(&(sw_app){ .width = 300, .height = 100, .draw = draw });
}
C

"$swan" agent shot pad --size 400x90 --type 'a  b' --key enter --click Clear --click Pi --key left \
	--key backspace --key ctrl+s >out 2>err || { cat out err; exit 1; }
grep -qx 'entered a  b' out
grep -qx 'saved 3.4 in 400 x 90' out
if grep '^swan: pad' err; then exit 1; fi
# The size is in the PNG's header.
[ "$(od -An -tu1 -j16 -N8 pad.png | tr -s ' ')" = ' 0 0 1 144 0 0 0 90' ]

# "Pi" ends at 8 + 100 + 8 + 100, and the window's padding is at 192.
"$swan" agent shot pad --size 200x90 >out 2>err
grep -q 'pad.c:14: "Pi" is 24 px past the right of the div around it$' err

for wrong in '--click Nothing' '--key nokey' '--size 20'; do
	# shellcheck disable=SC2086
	if "$swan" agent shot pad $wrong >out 2>&1; then
		echo "cli-shot: shot pad $wrong should fail"
		exit 1
	fi
done
# A release build takes pictures at any size, but leaves out input and warnings.
"$swan" build pad >out 2>&1
SWAN_SHOT=release.png SWAN_SHOT_SIZE=200x90 ./pad >out 2>err
[ -s release.png ] && [ ! -s err ]
if SWAN_SHOT=release.png SWAN_SHOT_INPUT='key enter' ./pad >out 2>&1; then exit 1; fi
grep -q 'SWAN_SHOT_INPUT needs a debug build' out
"$swan" build pad --debug >out 2>&1
SWAN_SHOT=debug.png SWAN_SHOT_INPUT='key ctrl+s' ./pad >out 2>&1
grep -q '^saved ' out
if "$swan" run pad --size 20x20 >out 2>&1; then exit 1; fi
echo 'cli-shot: ok'
