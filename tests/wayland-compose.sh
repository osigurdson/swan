#!/bin/sh
# Optional live test of dead keys and Compose in text fields: a virtual keyboard
# with a Czech layout types in a private compositor. Requires sway.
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
unset SWAN_SHOT SWAN_SHOT_SCALE SWAN_THEME XCOMPOSEFILE XDG_CONFIG_HOME
cat >fields.c <<'END'
#include "swan.h"
#include <stdio.h>
struct state {
    char one[32], two[32];
    int escapes;
};
static void draw(sw_ui *ui, void *data) {
    struct state *s = data;
    sw_input(ui, s->one, sizeof s->one);
    sw_input(ui, s->two, sizeof s->two);
    s->escapes += sw_shortcut(ui, "escape");
    printf("[%s] [%s] escapes %d\n", s->one, s->two, s->escapes);
    fflush(stdout);
}
int main(void) {
    struct state s = { 0 };
    return sw_run(&(sw_app){ .name = "fields", .draw = draw, .state = &s });
}
END
"$root/cli/swan" build fields
# shellcheck disable=SC2046
${CC:-cc} -std=c11 -O1 -Wno-deprecated-declarations -o vp "$root/tests/virtual-pointer.c" $(pkg-config --cflags --libs wayland-client xkbcommon)
unset DISPLAY WAYLAND_DISPLAY SWAYSOCK
export HOME="$dir" XDG_STATE_HOME="$dir/state" LC_ALL=C.UTF-8
export XDG_RUNTIME_DIR="$dir" WLR_BACKENDS=headless WLR_RENDERER=pixman
export WLR_LIBINPUT_NO_DEVICES=1
export KEYBOARD_LAYOUT=cz KEYBOARD_OPTIONS=compose:ralt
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

# Type into a new app, and compare its last frame. The first field has the
# focus after one Tab. Keys: 15 Tab, 13 the acute and with Shift the caron,
# 18 e, 32 d, 45 x, 30 a, 57 space, 1 Escape, 14 Backspace, 21 z, 100 Compose,
# 39 the double quote with Shift.
check() {
	name=$1 want=$2
	shift 2
	./fields >log 2>err &
	app=$!
	for i in $(seq 1 200); do
		if [ -s log ] && swaymsg -t get_tree | grep -q '"app_id": "fields"'; then break; fi
		sleep .05
	done
	./vp 1000 500 tap 15 wait 60 "$@" wait 100
	kill -0 "$app" || { cat err; exit 1; }
	got=$(tail -n 1 log)
	[ "$got" = "$want" ] || { echo "$name: got $got, wanted $want"; cat err; exit 1; }
	kill "$app"
	wait "$app" 2>/dev/null || :
}
check 'acute and caron' '[éď] [] escapes 0' \
	tap 13 tap 18 mods 1 tap 13 mods 0 tap 32
check 'compose' '[ä] [] escapes 0' \
	tap 100 mods 1 tap 39 mods 0 tap 30
check 'accent and space' "['] [] escapes 0" tap 13 tap 57
check 'no such letter' '[xe] [] escapes 0' tap 13 tap 45 tap 18
check 'Escape cancels, and keeps the focus' '[e] [] escapes 0' \
	tap 13 tap 1 tap 18
check 'Backspace cancels' '[ee] [] escapes 0' \
	tap 18 tap 13 tap 14 tap 18
# The first field is at the top of the window.
check 'a click cancels' '[e] [] escapes 0' \
	tap 13 wait 60 to 60 24 wait 60 down up wait 60 tap 18
check 'another field' '[] [e] escapes 0' tap 13 tap 15 wait 60 tap 18
# Held longer than the repeat delay.
check 'no repeats' '[é] [] escapes 0' \
	press 13 wait 900 release 13 press 18 wait 900 release 18
check 'one step to undo' '[a ] [] escapes 0' \
	tap 30 tap 57 tap 45 tap 13 tap 18 tap 45 wait 60 mods 4 tap 21 mods 0
echo 'wayland-compose: ok'
