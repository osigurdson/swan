#!/bin/sh
# The theme picker's commands: finding themes, using one, and keeping the last
# one when that fails. Everything is in a temporary home folder.
set -eu
root=$PWD
dir=$(mktemp -d)
trap 'chmod -R u+w "$dir"; rm -rf "$dir"' EXIT
export HOME="$dir/home" XDG_DATA_HOME="$dir/share" XDG_CACHE_HOME="$dir/cache"
unset XDG_CONFIG_HOME XDG_STATE_HOME SWAN_THEME SWAN_SHOT
mkdir -p "$HOME/.config/swan/themes/mine/backgrounds" "$dir/app"
fail() { echo "swan-themes: $1" >&2; exit 1; }
# Before anything else, so that the real settings are never reached.
. "$root/tests/fake-gsettings.sh"
fake_gsettings "$dir/gsettings"
cd "$dir/app"
echo "$root" >.swan-local
cp "$root/showcase/swan-themes.c" .
"$root/cli/swan" build --debug swan-themes >build.log 2>&1 || { cat build.log; exit 1; }
themes=$dir/app/swan-themes
current=$HOME/.local/state/swan/current

[ "$($themes current)" = dark ] || fail "nothing chosen isn't dark"
[ ! -e "$HOME/.local" ] || fail "looking made files"
printf 'accent = "#81a1c1"\nbackground = "#2e3440"\nforeground = "#d8dee9"\n' \
	>"$HOME/.config/swan/themes/mine/colors.toml"
echo picture >"$HOME/.config/swan/themes/mine/backgrounds/1.png"
mkdir "$HOME/.config/swan/themes/broken" "$HOME/.config/swan/themes/empty"
echo 'background = "#2e' >"$HOME/.config/swan/themes/broken/colors.toml"
chmod -R a-w "$HOME/.config/swan/themes/mine"
before=$(cd "$HOME/.config" && find . -type f -exec cksum {} + | sort)

$themes list >list 2>/dev/null
[ "$(wc -l <list)" = 31 ] || fail "wrong number of themes"
grep -qx mine list || fail "a theme of one's own isn't listed"
! grep -qx broken list || fail "a broken theme is listed"

$themes set mine 2>/dev/null
[ "$($themes current)" = mine ] || fail "set didn't"
cmp "$current/theme/colors.toml" "$HOME/.config/swan/themes/mine/colors.toml"
$themes set "Tokyo Night" 2>/dev/null
[ "$(cat "$current/theme.name")" = tokyo-night ] || fail "a name with a space"
grep -qx 'swan_primary = "#7aa2f7"' "$current/theme/colors.toml" || fail "colours"
[ "$(ls -A "$current" | sort | tr '\n' ' ')" = "theme theme.name " ] || fail "left files behind"

# Nothing changes when it can't be done.
for name in broken missing ../mine ''; do
	! $themes set "$name" 2>/dev/null || fail "set '$name' worked"
done
if [ "$(id -u)" != 0 ]; then
	chmod a-w "$current"
	! $themes set nord 2>/dev/null || fail "set worked in a read-only folder"
	chmod u+w "$current"
fi
# The name can't be replaced, after the theme has been.
rm "$current/theme.name"
mkdir -p "$current/theme.name/x"
cp "$current/theme/colors.toml" kept
! $themes set nord 2>/dev/null || fail "set worked without a name"
cmp kept "$current/theme/colors.toml" || fail "the last theme is gone"
rm -r "$current/theme.name"

# Simulate a filesystem without RENAME_EXCHANGE on first use and replacement.
cc -shared -fPIC -x c -o "$dir/fallback.so" - <<'EOF'
#include <errno.h>
int renameat2(int a, const char *b, int c, const char *d, unsigned flags) {
    errno = EOPNOTSUPP;
    return -1;
}
EOF
for name in nord light; do
    ASAN_OPTIONS="${ASAN_OPTIONS:-}:verify_asan_link_order=0" LD_PRELOAD="$dir/fallback.so" \
        XDG_STATE_HOME="$dir/fallback" XDG_CONFIG_HOME="$dir/config" $themes set "$name"
    [ "$(cat "$dir/fallback/swan/current/theme.name")" = "$name" ] || fail "fallback rename"
done

# Many at once leave one whole theme.
for name in nord light dracula ayu vague; do $themes set $name 2>/dev/null & done
wait
name=$($themes current)
cp "$current/theme/colors.toml" kept
$themes set "$name" 2>/dev/null
cmp kept "$current/theme/colors.toml" || fail "the name isn't the theme's"

[ "$before" = "$(cd "$HOME/.config" && find . -type f -exec cksum {} + | sort)" ] ||
	fail "it changed a theme"
XDG_STATE_HOME=$dir/state XDG_CONFIG_HOME=$dir/config $themes set nord
[ "$(cat "$dir/state/swan/current/theme.name")" = nord ] || fail "XDG_STATE_HOME"
! XDG_CONFIG_HOME=$dir/config $themes set mine 2>/dev/null || fail "XDG_CONFIG_HOME"
rm -r "$current"
mkdir -p "$HOME/.local/state/omarchy/current/theme"
cp kept "$HOME/.local/state/omarchy/current/theme/colors.toml"
echo matte >"$HOME/.local/state/omarchy/current/theme.name"
[ "$($themes current)" = matte ] || fail "Omarchy's theme"
! $themes nonsense 2>/dev/null || fail "an unknown command worked"
SWAN_SHOT=window.png $themes 2>/dev/null
[ -s window.png ] || fail "no window"
echo 'swan-themes: ok'
