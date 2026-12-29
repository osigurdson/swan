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

# Light or dark, for swan and for the others.
setting() { sed -n "s/^$1='\(.*\)'/\1/p" "$gsettings/values"; }
is() { # THEME MODE
	[ "$($themes current)" = "$1" ] || fail "$3: expected $1, got $($themes current)"
	[ "$(setting color-scheme)" = "prefer-$2" ] || fail "$3: the setting isn't $2"
	[ "$($themes mode)" = "$2" ] || fail "$3: the mode isn't $2"
}
pair=$HOME/.config/swan/theme-pair.toml

[ "$($themes current)" = dark ] || fail "nothing chosen isn't dark"
[ "$($themes mode)" = light ] || fail "the mode isn't the setting"
$themes list >/dev/null
[ ! -e "$HOME/.config/swan/theme-pair.toml" ] || fail "looking made a pair"
! grep -q '^set' "$gsettings/log" || fail "looking changed a setting"
[ ! -e "$HOME/.local" ] || fail "looking made files"
printf 'accent = "#81a1c1"\nbackground = "#2e3440"\nforeground = "#d8dee9"\n' \
	>"$HOME/.config/swan/themes/mine/colors.toml"
echo picture >"$HOME/.config/swan/themes/mine/backgrounds/1.png"
mkdir "$HOME/.config/swan/themes/broken" "$HOME/.config/swan/themes/empty"
echo 'background = "#2e' >"$HOME/.config/swan/themes/broken/colors.toml"
chmod -R a-w "$HOME/.config/swan/themes/mine"
before=$(cd "$HOME/.config/swan/themes" && find . -type f -exec cksum {} + | sort)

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

# The pair. A theme's partner is of its family, or swan's own.
for names in gruvbox-light:gruvbox latte:catppuccin rose-pine-dawn:rose-pine \
	flexoki-light:flexoki github-light:github-dark light:nord:dark mine:dark:light; do
	first=${names%%:*} rest=${names#*:}
	rm -f "$pair"
	$themes set "$first" 2>/dev/null
	case $names in
	mine:*) is mine dark "set $first"; $themes toggle 2>/dev/null; is light light "$names" ;;
	light:*) is light light "set $first"; $themes toggle 2>/dev/null; is dark dark "$names" ;;
	*)
		is "$first" light "set $first"
		$themes toggle 2>/dev/null
		is "$rest" dark "toggle from $first"
		[ "$(cat "$pair")" = "light = \"$first\"" ] || fail "toggle chose a theme"
		$themes toggle 2>/dev/null
		is "$first" light "toggle back to $first"
		rm "$pair"
		$themes set "$rest" 2>/dev/null
		$themes light 2>/dev/null
		is "$first" light "light from $rest"
		;;
	esac
done
# Two choices, a light theme and a dark one of any family. Neither replaces the
# other, however often they are switched.
chosen() { printf 'light = "%s"\ndark = "%s"\n' "$1" "$2" | cmp - "$pair" || fail "the pair isn't $1 and $2"; }
rm -f "$pair"
$themes set nord 2>/dev/null
$themes set gruvbox-light 2>/dev/null
chosen gruvbox-light nord
for i in 1 2; do
	$themes toggle 2>/dev/null
	is nord dark "toggle to the dark choice"
	chosen gruvbox-light nord
	$themes toggle 2>/dev/null
	is gruvbox-light light "toggle to the light choice"
	chosen gruvbox-light nord
done
$themes dark 2>/dev/null
$themes dark 2>/dev/null
is nord dark "dark twice"
$themes set dracula 2>/dev/null
chosen gruvbox-light dracula
$themes light 2>/dev/null
is gruvbox-light light "the light choice, after another dark one"
$themes set latte 2>/dev/null
chosen latte dracula
$themes toggle 2>/dev/null
is dracula dark "the dark choice, after another light one"

# Themes of one's own go on the right side, whatever their names.
mkdir "$HOME/.config/swan/themes/my \"day\""
printf 'background = "#fdf6e3"\nforeground = "#073642"\n' \
	>"$HOME/.config/swan/themes/my \"day\"/colors.toml"
$themes set 'my "day"' 2>/dev/null
is 'my "day"' light "a light one of one's own"
$themes set mine 2>/dev/null
is mine dark "a dark one of one's own"
$themes toggle 2>/dev/null
is 'my "day"' light "back to one's own"
rm -r "$HOME/.config/swan/themes/my \"day\""

# Swan light and the rest dark: one toggle makes both light.
printf 'light = "latte"\n' >"$pair"
$themes set latte 2>/dev/null
echo "color-scheme='prefer-dark'" >"$gsettings/values"
$themes toggle 2>/dev/null
is latte light "toggle when they differ"

# A theme that was in use before there were pairs isn't lost.
$themes set mine 2>/dev/null
rm "$pair"
$themes toggle 2>/dev/null
$themes toggle 2>/dev/null
is mine dark "a theme from before the pair"

# Old GTK apps, unless their theme is someone else's.
printf "%s\n" "color-scheme='prefer-dark'" "gtk-theme='Adwaita-dark'" >"$gsettings/values"
$themes light 2>/dev/null
[ "$(setting gtk-theme)" = Adwaita ] || fail "gtk-theme isn't light"
$themes dark 2>/dev/null
[ "$(setting gtk-theme)" = Adwaita-dark ] || fail "gtk-theme isn't dark"
printf "%s\n" "color-scheme='prefer-dark'" "gtk-theme='Yaru'" >"$gsettings/values"
$themes light 2>/dev/null
[ "$(setting gtk-theme)" = Yaru ] || fail "it changed someone's gtk-theme"

# What isn't right in the pair file counts as no choice.
wrong() { # FILE WARNING THEME
	printf '%b' "$1" >"$pair"
	$themes "${4:-dark}" 2>err || fail "$1: failed"
	grep -q "theme-pair.toml: $2" err || { cat err; fail "$1: no warning"; }
	[ "$($themes current)" = "$3" ] || fail "$1: got $($themes current)"
	[ "$(cat "$pair")" = "$(printf '%b' "$1")" ] || fail "$1: the file changed"
}
wrong 'light = "gruvbox-light"\ndark = "gone"\n' 'there is no theme called "gone"' gruvbox
wrong 'light = "latte"\ndark = "github-light"\n' "github-light isn't dark" catppuccin
wrong 'light = "latte"\ndark = "nord\n' "can't read line 2" catppuccin
wrong 'light = latte\ndark = "nord"\n' "can't read line 1" nord
wrong 'nonsense\ndark = "nord" # mine\n' "can't read line 1" nord
$themes set latte 2>/dev/null
printf 'light = "latte"\ndark = "nord"\n' | cmp - "$pair" || fail "set didn't mend the pair"
# A link to someone's dotfiles stays one.
mv "$pair" "$dir/dotfile"
ln -s "$dir/dotfile" "$pair"
$themes set flexoki 2>/dev/null
[ -L "$pair" ] && grep -qx 'dark = "flexoki"' "$dir/dotfile" || fail "the link to the pair"
rm "$pair"

# Without gsettings, or when it fails, swan's theme still changes.
alone() { # WHAT
	$themes set gruvbox-light 2>err || fail "$1: set failed"
	grep -q "only Swan's theme" err || fail "$1: no warning"
	for want in gruvbox gruvbox-light gruvbox; do
		$themes toggle 2>err || fail "$1: toggle failed"
		grep -q "only Swan's theme" err || fail "$1: no warning"
		[ "$($themes current)" = $want ] || fail "$1: toggle isn't $want"
	done
}
$themes set light 2>/dev/null
$themes set gruvbox 2>/dev/null
$themes light 2>/dev/null
touch "$gsettings/fail"
alone failing
[ "$($themes mode)" = dark ] || fail "the mode isn't the theme's"
rm "$gsettings/fail"
# One that can be read but not changed still says light.
$themes light 2>/dev/null
touch "$gsettings/fail-set"
for want in gruvbox gruvbox-light gruvbox; do
	$themes toggle 2>err || fail "toggle failed without set"
	[ "$($themes current)" = $want ] || fail "toggle without set isn't $want"
	[ $want = gruvbox-light ] || grep -q "only Swan's theme" err || fail "no warning without set"
done
rm "$gsettings/fail-set"
with=$PATH
mkdir "$dir/bin"
for tool in grep sed cat; do ln -s "$(command -v $tool)" "$dir/bin/"; done
PATH=$dir/bin
! command -v gsettings >/dev/null || fail "there is still a gsettings"
alone missing
PATH=$with

# Many toggles leave a whole theme, which is what the setting says. An even
# number of them ends where it began.
$themes set gruvbox-light 2>/dev/null
for i in 1 2 3 4 5 6 7 8 9 10; do $themes toggle 2>/dev/null & done
wait
is gruvbox-light light "ten toggles"
$themes toggle 2>/dev/null
cp "$current/theme/colors.toml" kept
$themes set gruvbox 2>/dev/null
cmp kept "$current/theme/colors.toml" || fail "the toggled theme isn't whole"

# Many at once leave one whole theme.
for name in nord light dracula ayu vague; do $themes set $name 2>/dev/null & done
wait
name=$($themes current)
cp "$current/theme/colors.toml" kept
$themes set "$name" 2>/dev/null
cmp kept "$current/theme/colors.toml" || fail "the name isn't the theme's"

[ "$before" = "$(cd "$HOME/.config/swan/themes" && find . -type f -exec cksum {} + | sort)" ] ||
	fail "it changed a theme"
XDG_STATE_HOME=$dir/state XDG_CONFIG_HOME=$dir/config $themes set nord
[ "$(cat "$dir/state/swan/current/theme.name")" = nord ] || fail "XDG_STATE_HOME"
! XDG_CONFIG_HOME=$dir/config $themes set mine 2>/dev/null || fail "XDG_CONFIG_HOME"

# unset gives up the choice and what was written for it, and nothing else.
$themes set nord 2>/dev/null
before=$(cksum "$pair" "$gsettings/values")
$themes unset || fail "unset"
[ "$($themes current)" = dark ] || fail "unset left a theme"
[ ! -e "$current" ] || fail "unset left files"
[ "$before" = "$(cksum "$pair" "$gsettings/values")" ] || fail "unset changed the pair or a setting"
$themes unset || fail "unset twice"
XDG_STATE_HOME=$dir/unused $themes unset || fail "unset of nothing"
[ ! -e "$dir/unused" ] || fail "unset made files"
$themes set nord 2>/dev/null
echo note >"$current/theme/note"
$themes unset || fail "unset beside someone's file"
[ -e "$current/theme/note" ] && [ "$($themes current)" = dark ] || fail "unset took someone's file"

# With Omarchy, in either of its places, apps follow it until a theme is set, and
# the settings are never written. Each has a new home folder.
printf "%s\n" "color-scheme='prefer-light'" "gtk-theme='Adwaita'" >"$gsettings/values"
all() { (cd "$HOME" && find . ! -type d ! -name theme.lock -exec cksum {} + | sort); }
for place in .local/state .config; do
	export HOME="$dir/omarchy$place"
	omarchy=$HOME/$place/omarchy/current
	current=$HOME/.local/state/swan/current
	pair=$HOME/.config/swan/theme-pair.toml
	mkdir -p "$omarchy/theme"
	printf 'background = "#101010"\nforeground = "#eeeeee"\n' >"$omarchy/theme/colors.toml"
	echo matte >"$omarchy/theme.name"
	: >"$gsettings/log"
	before=$(all)
	[ "$($themes current)" = matte ] || fail "Omarchy's theme"
	[ "$($themes mode)" = dark ] || fail "the mode isn't Omarchy's"
	for name in light dark toggle; do
		! $themes $name 2>err || fail "$name took over from Omarchy"
		grep -q "follow Omarchy's theme, so switch it there.*swan-themes set NAME" err ||
			fail "$name doesn't say why"
	done
	$themes unset 2>err || fail "unset with Omarchy"
	[ ! -s err ] || fail "unset with Omarchy says something"
	SWAN_SHOT=omarchy.png $themes 2>/dev/null
	[ "$before" = "$(all)" ] && [ ! -e "$HOME/.local/state/swan" ] ||
		fail "following Omarchy, it wrote something"

	$themes set nord 2>err || fail "set with Omarchy"
	grep -q 'no longer follow Omarchy.*swan-themes unset' err || fail "set doesn't say it took over"
	$themes set gruvbox-light 2>err
	[ ! -s err ] || { cat err; fail "set says it twice"; }
	[ "$($themes mode)" = light ] || fail "the mode isn't the theme's"
	for want in nord gruvbox-light nord; do
		$themes toggle 2>err || fail "toggle with Omarchy"
		[ ! -s err ] || fail "toggle with Omarchy warns"
		[ "$($themes current)" = $want ] || fail "toggle with Omarchy isn't $want"
	done
	[ "$($themes mode)" = dark ] || fail "the mode isn't the theme's"
	cp "$pair" chosen-pair
	$themes unset || fail "unset, back to Omarchy"
	[ "$($themes current)" = matte ] || fail "unset isn't back to Omarchy"
	cmp chosen-pair "$pair" || fail "unset changed the pair"
	rm "$pair"
	[ "$before" = "$(all)" ] || fail "Omarchy's files changed"
	# A link to Omarchy's folder isn't followed.
	ln -s "$omarchy" "$current"
	$themes unset || fail "unset of a link"
	[ ! -e "$current" ] && [ "$before" = "$(all)" ] || fail "unset went through a link"
	[ ! -s "$gsettings/log" ] || fail "gsettings was used with Omarchy"
done
! $themes nonsense 2>/dev/null || fail "an unknown command worked"
SWAN_SHOT=window.png $themes 2>/dev/null
[ -s window.png ] || fail "no window"
echo 'swan-themes: ok'
