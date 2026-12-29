#!/bin/sh
# Optional live test of settings in real windows: swan run, a built app, swan
# run --watch across a reload, and an installed app. Requires sway.
set -eu
root=$PWD
dir=$(mktemp -d)
pids=
cleanup() {
	# shellcheck disable=SC2086
	[ -z "$pids" ] || kill $pids 2>/dev/null || :
	sleep .2
	rm -rf "$dir"
}
trap cleanup EXIT
export HOME="$dir/home" XDG_DATA_HOME="$dir/home/.local/share" XDG_CACHE_HOME="$dir/cache"
unset SWAN_SHOT SWAN_THEME SWAN_PREFS_FILE XDG_CONFIG_HOME XDG_STATE_HOME DISPLAY WAYLAND_DISPLAY SWAYSOCK
export XDG_RUNTIME_DIR="$dir" WLR_BACKENDS=headless WLR_RENDERER=pixman
export WLR_LIBINPUT_NO_DEVICES=1
mkdir -p "$HOME" "$dir/proj"
cd "$dir/proj"
echo "$root" >.swan-local
# Counts how often it was opened, and quits as apps do unless it should stay.
cat >count.c <<'END'
#include "swan.h"
#include <stdio.h>
#include <stdlib.h>
struct state {
    int opened;
};
static void start(sw_io *io, void *data) {
    struct state *s = data;
    sw_keep_int(io, "opened", &s->opened, 0, 1000);
    fprintf(stderr, "version 1 opened %d\n", s->opened);
    s->opened++;
}
static void draw(sw_ui *ui, void *data) {
    (void)data;
    sw_label(ui, "count");
    if (!getenv("STAY") && sw_window_rect(ui).w > 0)
        exit(0);
}
int main(void) {
    struct state state = { 0 };
    return sw_run(&(sw_app){ .state = &state, .start = start, .draw = draw });
}
END
echo 'output * mode 900x300' >"$dir/config"
sway -c "$dir/config" >"$dir/sway.log" 2>&1 &
pids=$!
for i in $(seq 1 100); do
	set -- "$dir"/wayland-[0-9]*
	[ ! -S "$1" ] || break
	sleep .05
done
export WAYLAND_DISPLAY=${1##*/}
[ -S "$dir/$WAYLAND_DISPLAY" ] || { cat "$dir/sway.log"; exit 1; }

fail() {
	echo "wayland-keep: $1" >&2
	cat log >&2
	exit 1
}
prefs=.build/count.prefs.toml
# Opened $1 times before, by the command that follows.
opened() {
	n=$1
	shift
	"$@" >log 2>&1 || fail "$* failed"
	grep -q "opened $n\$" log || fail "$*: expected $n"
}
swan=$root/cli/swan
opened 0 "$swan" run count
grep -qx 'opened = 1' $prefs
"$swan" build count >/dev/null 2>&1
opened 1 ./count
grep -q 'using saved settings from .*/proj/.build/count.prefs.toml' log
(cd / && "$dir/proj/count" >/dev/null 2>&1)
opened 3 "$swan" run count
# With -o, another app.
"$swan" build count -o other >/dev/null 2>&1
opened 0 ./other
opened 1 "$swan" run count -o other
[ ! -e "$HOME/.config" ]

# A reload saves the old code's value before the new code loads it.
STAY=1 "$swan" run count --watch >log 2>&1 &
watch=$!
pids="$watch $pids"
waits() {
	for i in $(seq 1 600); do
		! grep -q "$1" log || return 0
		sleep .05
	done
	fail "no $1"
}
waits 'version 1 opened 4'
sed 's/version 1/version 2/' count.c >new && mv new count.c
waits 'version 2 opened 5'
# Saved by itself, soon after.
for i in $(seq 1 60); do
	! grep -qx 'opened = 6' $prefs || break
	sleep .05
done
grep -qx 'opened = 6' $prefs
kill "$watch"
wait "$watch" 2>/dev/null || :
! grep -q 'AddressSanitizer\|runtime error' log || fail 'sanitizer'
[ ! -e "$HOME/.config" ]

# Installed, it starts afresh, and keeps them when installed again.
"$swan" install add count >/dev/null 2>&1
opened 0 "$HOME/.local/bin/count"
! grep -q 'using saved' log
"$swan" install add count >/dev/null 2>&1
opened 1 "$HOME/.local/bin/count"
grep -qx 'opened = 2' "$HOME/.config/swan/apps/count.toml"
grep -qx 'opened = 6' $prefs
echo 'wayland-keep: ok'
