#!/bin/sh
# Optional live test of sw_workspaces, sw_go_to_workspace and sw_active_title in
# a private sway with two monitors.
set -eu
root=$PWD
dir=$(mktemp -d)
cleanup() {
	for p in ${app:-} ${other:-} ${server:-}; do kill "$p" 2>/dev/null || :; done
	rm -rf "$dir"
}
trap cleanup EXIT
cd "$dir"
echo "$root" >.swan-local
unset SWAN_SHOT SWAN_SHOT_SCALE SWAN_THEME
cat >bar.c <<'END'
#include "swan.h"
#include <stdio.h>
#include <string.h>
static bool told(sw_io *io, void *data, ptrdiff_t n) {
    char *to = data;
    (void)io;
    to[n > 0 ? n - 1 : 0] = 0;
    return true;
}
static void start(sw_io *io, void *data) {
    sw_io_read(io, 0, data, 16, told);
}
static void draw(sw_ui *ui, void *data) {
    const sw_workspace *w;
    char *to = data;
    int count = sw_workspaces(ui, &w);
    printf("%d:", count);
    for (int i = 0; i < count; i++) {
        printf(" %s%s%s", w[i].name, w[i].active ? "*" : "",
               w[i].urgent ? "!" : "");
        if (*to && !strcmp(to, w[i].name)) {
            sw_go_to_workspace(ui, w[i].id);
            *to = 0;
        }
    }
    printf(" [%s]\n", sw_active_title(ui));
    fflush(stdout);
    sw_label(ui, "bar");
}
int main(void) {
    char to[16] = "";
    return sw_run(
        &(sw_app){ .name = "bar", .start = start, .draw = draw, .state = to });
}
END
cat >other.c <<'END'
#include "swan.h"
int main(void) {
    return sw_run(&(sw_app){ .name = "other window" });
}
END
"$root/cli/swan" build bar
"$root/cli/swan" build other
unset DISPLAY WAYLAND_DISPLAY SWAYSOCK
export HOME="$dir" XDG_STATE_HOME="$dir/state" # not the desktop's theme
export XDG_RUNTIME_DIR="$dir" WLR_BACKENDS=headless WLR_RENDERER=pixman
export WLR_LIBINPUT_NO_DEVICES=1 WLR_HEADLESS_OUTPUTS=2
printf '%s\n' 'default_border none' 'assign [app_id="bar"] workspace 2' \
	'workspace 1 output HEADLESS-1' 'workspace 2 output HEADLESS-2' \
	'workspace 10 output HEADLESS-1' 'workspace mail output HEADLESS-1' \
	'exec swaymsg workspace 2' >config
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
# Wait for the bar's last line to be this.
expect() {
	for i in $(seq 1 60); do
		[ "$(tail -n 1 log)" != "$1" ] || return 0
		sleep .05
	done
	echo "wayland-desktop: expected '$1', got:"
	cat log err
	exit 1
}
mkfifo in
# The bar stays in sight on the second monitor. The rest is on the first.
./bar <in >log 2>err &
app=$!
exec 3>in
expect '2: 1* 2* [bar]'
# The first frame already had the workspaces.
head -n 1 log | grep -q '^2: 1\* 2\* '
# By number, though they were made in another order, and names last.
swaymsg -q workspace mail
expect '2: 2* mail* []'
./other &
other=$!
expect '2: 2* mail* [other window]'
swaymsg -q workspace 10
expect '3: 2* 10* mail []'
# The bar can go there. An empty workspace goes away as it is left.
echo mail >&3
expect '2: 2* mail* [other window]'
swaymsg -q workspace 2
expect '2: 2* mail* [bar]'
swaymsg -q '[app_id="other window"] urgent enable'
expect '2: 2* mail*! [bar]'
kill "$other"
wait "$other" 2>/dev/null || :
other=
expect '2: 2* mail* [bar]'
# With nothing happening, it doesn't draw.
before=$(wc -l <log)
sleep .3
[ "$(wc -l <log)" = "$before" ]
swaymsg -q '[app_id="bar"] kill'
wait "$app"
app=
echo 'wayland-desktop: ok'
