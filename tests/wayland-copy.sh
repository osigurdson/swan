#!/bin/sh
# Optional live test of sw_copy, in a private sway, from an app with no text field:
# a virtual pointer clicks its button and a virtual keyboard types its shortcut.
# Requires sway and wl-paste.
set -eu
root=$PWD
dir=$(mktemp -d)
cleanup() {
	for p in ${app:-} ${server:-}; do kill "$p" 2>/dev/null || :; done
	rm -rf "$dir"
}
trap cleanup EXIT
cd "$dir"
echo "$root" >.swan-local
unset SWAN_SHOT SWAN_SHOT_SCALE SWAN_THEME
cat >copy.c <<'END'
#include "swan.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void draw(sw_ui *ui, void *data) {
    char *huge = data, text[32];
    static int copies;
    bool click = sw_btn(ui, "Copy", sw_s.w_px(100));
    if (click || sw_shortcut(ui, "right")) {
        snprintf(text, sizeof text, "%s %d", click ? "click" : "key", ++copies);
        printf("%s: %d, empty %d, huge %d\n", text, sw_copy(ui, text),
               sw_copy(ui, ""), sw_copy(ui, huge));
    }
    printf("ready\n");
    fflush(stdout);
}
int main(void) {
    char *huge = calloc((1 << 20) + 2, 1);
    memset(huge, 'x', (1 << 20) + 1);
    return sw_run(&(sw_app){ .name = "copy", .draw = draw, .state = huge });
}
END
"$root/cli/swan" build copy
# shellcheck disable=SC2046
${CC:-cc} -std=c11 -O1 -Wno-deprecated-declarations -o vp "$root/tests/virtual-pointer.c" $(pkg-config --cflags --libs wayland-client xkbcommon)
unset DISPLAY WAYLAND_DISPLAY SWAYSOCK
export HOME="$dir" XDG_STATE_HOME="$dir/state" # not the desktop's theme
export XDG_RUNTIME_DIR="$dir" WLR_BACKENDS=headless WLR_RENDERER=pixman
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
./copy >log 2>err &
app=$!
for i in $(seq 1 200); do
	if grep -q ready log && swaymsg -t get_tree | grep -q '"app_id": "copy"'; then break; fi
	sleep .05
done
expect() {
	got=$(timeout 5 wl-paste -n || :)
	[ "$got" = "$1" ] || { echo "wayland-copy: expected '$1', got '$got'"; cat log err; exit 1; }
}
./vp 1000 500 to 50 24 wait 60 down wait 60 up wait 100
expect 'click 1'
./vp 1000 500 to 50 24 wait 60 down wait 60 up wait 100
expect 'click 2'
./vp 1000 500 wait 200 press 106 release 106 wait 100
expect 'key 3'
grep -qx 'click 1: 1, empty 0, huge 0' log
grep -qx 'key 3: 1, empty 0, huge 0' log
kill -0 "$app" || { cat err; exit 1; }
echo 'wayland-copy: ok'
