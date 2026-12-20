#!/bin/sh
# swan install add|rm|ls: the icon and app menu entry, reinstalling, and removal, with an
# empty HOME. Builds small apps against this checkout, so it needs make and cc.
set -eu
repo=$PWD
swan=$repo/cli/swan
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
export HOME="$dir/home" XDG_DATA_HOME="$dir/home/.local/share" XDG_CACHE_HOME="$dir/cache"
mkdir -p "$HOME"
bin=$HOME/.local/bin
icons=$XDG_DATA_HOME/icons/hicolor/scalable/apps
apps=$XDG_DATA_HOME/applications

proj=$dir/proj
mkdir "$proj"
cd "$proj"
printf '%s\n' "$repo" >.swan-local
cat >clock.c <<'C'
#include "swan.h"

int main(void)
{
	struct swan_app app = {
		.name = "Clock Test",
		.width = 120,
		.height = 60,
	};
	return swan_run(&app);
}
C
cat >plain.c <<'C'
#include "swan.h"

int main(void)
{
	struct swan_app app = {.width = 120, .height = 60};
	return swan_run(&app);
}
C
cat >clock.svg <<'SVG'
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 256 256"><circle cx="128" cy="128" r="100" fill="#333"/></svg>
SVG

# Install with the app's own icon and an app menu entry.
"$swan" install add clock >out 2>&1 || { cat out; exit 1; }
[ -x "$bin/clock" ]
cmp -s clock.svg "$icons/swan-clock.svg"
desk=$apps/swan-clock.desktop
grep -qx 'Name=Clock Test' "$desk"
grep -qx "Exec=$bin/clock" "$desk"
grep -qx 'Icon=swan-clock' "$desk"
grep -qx 'Type=Application' "$desk"
grep -qx 'Terminal=false' "$desk"
if command -v desktop-file-validate >/dev/null 2>&1; then
	desktop-file-validate "$desk"
fi

# Reinstalling replaces the files rather than adding more.
"$swan" install add clock >/dev/null 2>&1
[ "$(ls -A "$icons" | wc -l)" -eq 1 ]
[ "$(ls "$apps" | grep -c '^swan-')" -eq 1 ]

# An app without an SVG gets the swan logo, and an entry titled by its name.
rm clock.svg
"$swan" install add clock >/dev/null 2>&1
grep -q '<path' "$icons/swan-clock.svg"
grep -q '<svg' "$icons/swan-clock.svg"
grep -qx 'Name=Clock Test' "$desk"
"$swan" install add plain >out2 2>&1
grep -q "so the menu shows plain" out2
[ -x "$bin/plain" ]
grep -qx 'Name=plain' "$apps/swan-plain.desktop"
grep -qx 'Icon=swan-plain' "$apps/swan-plain.desktop"
[ "$(ls -A "$icons" | wc -l)" -eq 2 ]

# ls lists what is installed, from the app menu entries.
"$swan" install ls >ls.out
grep -q '^clock  *Clock Test ' ls.out
grep -q '^plain  *plain ' ls.out

# rm removes only swan's files for the app.
echo keep >"$apps/other.desktop"
"$swan" install rm clock >out 2>&1
[ ! -e "$bin/clock" ] && [ ! -e "$desk" ] && [ ! -e "$icons/swan-clock.svg" ]
[ -x "$bin/plain" ]
[ -f "$apps/other.desktop" ]
if "$swan" install rm clock >/dev/null 2>&1; then exit 1; fi
if "$swan" install rm ../plain >/dev/null 2>&1; then exit 1; fi
if "$swan" install rm >/dev/null 2>&1; then exit 1; fi
"$swan" install ls | grep -q '^plain '
! "$swan" install ls | grep -q '^clock '

# A bare name, the old form, and the old uninstall command are refused.
if "$swan" install plain >/dev/null 2>&1; then exit 1; fi
if "$swan" uninstall plain >/dev/null 2>&1; then exit 1; fi

# The old flag is gone.
if "$swan" install add plain --desktop >/dev/null 2>&1; then exit 1; fi

echo 'cli-install: ok'
