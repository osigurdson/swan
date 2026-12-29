#!/bin/sh
# Optional live test of following the desktop's theme: apps in a private
# compositor change colour, and those with a theme of their own don't. Requires
# sway, grim and ImageMagick.
set -eu
root=$PWD
dir=$(mktemp -d)
pids=
cleanup() {
	# shellcheck disable=SC2086
	[ -z "$pids" ] || kill $pids 2>/dev/null || :
	rm -rf "$dir"
}
trap cleanup EXIT
# swan-themes changes the desktop's settings too, but never the real ones.
. "$root/tests/fake-gsettings.sh"
fake_gsettings "$dir/gsettings"
cd "$dir"
echo "$root" >.swan-local
unset SWAN_SHOT SWAN_SHOT_SCALE SWAN_THEME XDG_CONFIG_HOME
cat >follows.c <<'END'
#include "swan.h"
static void draw(sw_ui *ui, void *data) {
    (void)data;
    sw_label(ui, sw_theme_name(ui));
}
int main(void) {
    return sw_run(&(sw_app){ .draw = draw });
}
END
sed 's/\.draw = draw/.draw = draw, .theme = "dracula"/' follows.c >own.c
# It follows the desktop until its first frame.
sed 's/(void)data;/(void)data; sw_set_theme(ui, "dracula");/' follows.c >late.c
cp "$root/showcase/swan-themes.c" .
for app in follows own late swan-themes; do "$root/cli/swan" build "$app" >/dev/null 2>&1; done
unset DISPLAY WAYLAND_DISPLAY SWAYSOCK
export HOME="$dir/home" XDG_STATE_HOME="$dir/home/.local/state"
export XDG_RUNTIME_DIR="$dir" WLR_BACKENDS=headless WLR_RENDERER=pixman
export WLR_LIBINPUT_NO_DEVICES=1
mkdir home
printf '%s\n' 'default_border none' 'output * mode 900x300' >config
sway -c "$dir/config" >sway.log 2>&1 &
pids=$!
for i in $(seq 1 100); do
	set -- "$dir"/wayland-[0-9]*
	[ ! -S "$1" ] || break
	sleep .05
done
export WAYLAND_DISPLAY=${1##*/}
[ -S "$dir/$WAYLAND_DISPLAY" ] || { cat sway.log; exit 1; }

# Four side by side, from left to right.
n=0
for app in follows own late follows; do
	n=$((n + 1))
	SWAN_DEBUG=1 ./$app 2>log$n &
	pids="$! $pids"
	for i in $(seq 1 100); do
		! grep -q frame log$n || break
		sleep .05
	done
done
# The colours at the bottom of each window.
colours() {
	grim out.png
	for x in 112 337 562 787; do
		magick out.png -format "%[hex:u.p{$x,280}] " info:
	done | tr 'A-F' 'a-f'
}
shows() {
	for i in $(seq 1 40); do
		got=$(colours)
		[ "$got" != "$1 " ] || return 0
		sleep .05
	done
	echo "wayland-themes: expected $1, got $got" >&2
	exit 1
}
shows '1e1e22 282a36 282a36 1e1e22'
./swan-themes set nord
shows '2e3440 282a36 282a36 2e3440'
./swan-themes set light
shows 'ffffff 282a36 282a36 ffffff'
# One frame for each change, though each is several changes to files.
[ "$(grep -c 'because theme' log1)" = 2 ] || { cat log1; exit 1; }
! grep -q 'because theme' log2 log3
# By hand, and by hand but wrong.
colors=$XDG_STATE_HOME/swan/current/theme/colors.toml
printf 'bg = "#102030"\nfg = "#ffffff"\n' >"$colors"
shows '102030 282a36 282a36 102030'
echo 'bg = "#10' >"$colors"
sleep .3
shows '102030 282a36 282a36 102030'
rm -r "$XDG_STATE_HOME/swan"
shows '1e1e22 282a36 282a36 1e1e22'
# Omarchy's theme, until one is chosen, and again after unset.
omarchy=$HOME/.local/state/omarchy/current
mkdir -p "$omarchy/theme"
echo omarchy >"$omarchy/theme.name"
printf 'bg = "#203040"\nfg = "#ffffff"\n' >"$omarchy/theme/colors.toml"
shows '203040 282a36 282a36 203040'
! ./swan-themes toggle 2>/dev/null || exit 1
./swan-themes set nord
shows '2e3440 282a36 282a36 2e3440'
./swan-themes unset
shows '203040 282a36 282a36 203040'
# With nothing happening, they do nothing.
sleep .3
before=$(cat log1 log4 | wc -l)
sleep .5
[ "$(cat log1 log4 | wc -l)" = "$before" ]
echo 'wayland-themes: ok'
