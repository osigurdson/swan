#!/bin/sh
# swan agent docs, without a library that is built or an app. make check tests that it has every call.
set -eu
repo=$PWD
swan=$repo/cli/swan
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
export HOME="$dir/home" XDG_CACHE_HOME="$dir/cache" XDG_DATA_HOME="$dir/share"
mkdir "$HOME" "$dir/linked" "$dir/own"

says() { # TEXT ARGS...
	text=$1
	shift
	"$swan" agent docs "$@" >out
	grep -qxF -- "$text" out || { echo "cli-docs: swan agent docs $* doesn't say: $text"; cat out; exit 1; }
}
fails() { # TEXT ARGS...
	text=$1
	shift
	if "$swan" agent docs "$@" >out 2>&1; then
		echo "cli-docs: swan agent docs $* should fail"
		exit 1
	fi
	grep -qF -- "$text" out || { echo "cli-docs: swan agent docs $* doesn't say: $text"; cat out; exit 1; }
}

cd "$dir/linked"
printf '%s\n' "$repo" >.swan-local
says '  input     Text fields, the keyboard and the clipboard'
# A topic has a sentence on each call, and a macro shows the arguments of the function behind it.
says 'bool sw_btn(sw_ui *ui, const char *text, styles...)' controls
says '    A button labelled with text.' controls
if grep -q 'Identity follows' out; then exit 1; fi
says 'Identity follows the source file and line within the enclosing scopes.' sw_btn
# Several at once, short names, fields, constants and members of a group of styles.
"$swan" agent docs sw_btn gap >out
grep -qx 'sw_s.gap(float n), sw_s.gap_px(float n)' out
grep -q '^bool sw_btn(' out
says 'sw_app' max_width
says 'sw_dock_place' SW_DOCK_TOP
says 'sw_s.text' sw_s.text.lg
says 'sw_c' sw_c.primary
says 'bool sw_sys_read_battery(struct sw_sys_battery_info *battery)' system
# A search, in quotes or not.
says 'void sw_io_keep_int(sw_io *io, const char *name, int *value, int min, int max)' save preferences
says 'void sw_io_keep_int(sw_io *io, const char *name, int *value, int min, int max)' 'save preferences'
says 'bool sw_copy(sw_ui *ui, const char *text)' clipboard
says 'sw_s.overflow_y_auto' styles scroll
says 'topic events' timer countdown
says 'topic settings' remember setting
says '    An icon, for sw_icon and sw_s.icon. Include swan-icons.h.' sw_icon_trash_2
says 'topic events' timer every second
# From the start of a word: not string.
says 'void sw_radial_progress(sw_ui *ui, float percent, styles...)' ring
if grep -q '^bool sw_input(' out; then exit 1; fi
says 'sw_icon_zoom_in sw_icon_zoom_out' icons zoom
# What isn't there, also beside something that is.
fails 'has no sw_buton' sw_btn sw_buton
grep -q '^bool sw_btn(' out
fails 'mentions xyzzy' xyzzy
fails 'no icon has that' icons xyzzy
fails 'unknown option' --nothing
[ "$(ls -A)" = "$(printf '%s\n' .swan-local out)" ]

# A --project folder has headers of its own, and nothing is compiled.
cd "$dir/own"
: >swan.o
sed 's/A button labelled with text/My own button/' "$repo/include/swan.h" >swan.h
says '    My own button.' controls
echo 'int x;' >swan.h
fails 'too old' controls
rm swan.h swan.o
fails "swan isn't installed" controls
[ ! -e "$XDG_CACHE_HOME" ] || [ -z "$(find "$XDG_CACHE_HOME" -name '*.a')" ]
echo 'cli-docs: ok'
