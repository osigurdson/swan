#!/bin/sh
# swan install add|update|rm|ls: the icon and app menu entry, reinstalling, and removal, with an
# empty HOME. Builds small apps against this checkout, so it needs make and cc.
set -eu
repo=$PWD
swan=$repo/cli/swan
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
export HOME="$dir/home" XDG_DATA_HOME="$dir/home/.local/share" XDG_CACHE_HOME="$dir/cache"
unset XDG_CONFIG_HOME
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

int main(void) {
    sw_app app = {
        .name = "Clock Test",
        .width = 120,
        .height = 60,
    };
    return sw_run(&app);
}
C
cat >plain.c <<'C'
#include "swan.h"

int main(void) {
    sw_app app = { .width = 120, .height = 60 };
    return sw_run(&app);
}
C
cat >clock.svg <<'SVG'
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 256 256"><circle cx="128" cy="128" r="100" fill="#333"/></svg>
SVG

# A compiler can lack the sanitizers that debug builds use, as Fedora's gcc does alone.
mkdir "$dir/lacking"
cat >"$dir/lacking/cc" <<SH
#!/bin/sh
case " \$* " in *" -fsanitize="*) echo "cannot find libasan" >&2; exit 1 ;; esac
exec $(command -v cc) "\$@"
SH
chmod +x "$dir/lacking/cc"
"$swan" doctor >out 2>&1 || : # no version is installed here
grep -q '✓.* the sanitizers, for debug builds' out
CC="$dir/lacking/cc" "$swan" doctor >out 2>&1 || :
grep -q 'sanitizers: not found; debug builds need them' out

# Install with the app's own icon and an app menu entry.
"$swan" install add clock >out 2>&1 || { cat out; exit 1; }
[ -x "$bin/clock" ]
cmp -s clock.svg "$icons/swan-clock.svg"
desk=$apps/swan-clock.desktop
grep -qx 'Name=Clock Test' "$desk"
grep -qx "Exec=$bin/clock" "$desk"
grep -qx 'Icon=swan-clock' "$desk"
# Taskbars find the running window's icon by its app_id, which is the .name.
grep -qx 'StartupWMClass=Clock Test' "$desk"
grep -qx 'Type=Application' "$desk"
grep -qx 'Terminal=false' "$desk"
if command -v desktop-file-validate >/dev/null 2>&1; then
	desktop-file-validate "$desk"
fi

# Release builds leave out the tables for tracing a crash, swan's own included.
# What is left, from the C library, is under 1 KiB.
eh=$(objdump -h "$bin/clock" | awk '$2 == ".eh_frame" { print $3 }')
[ "$(printf '%d' "0x${eh:-0}")" -lt 1024 ]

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
# Without a .name, the app_id is the executable's name.
grep -qx 'StartupWMClass=plain' "$apps/swan-plain.desktop"
[ "$(ls -A "$icons" | wc -l)" -eq 2 ]

# -o renames the executable. That changes the app_id only without a .name. A .name
# that isn't a string literal can't be read, so it counts as none.
{ echo '#define NAME "Other"' && sed 's/"Clock Test"/NAME/' clock.c; } >macro.c
sed 's/"Clock Test"/"The \\"C:\\\\\\" clock"/' clock.c >quoted.c
grep -qF '.name = NAME,' macro.c
grep -qF '.name = "The \"C:\\\" clock",' quoted.c
"$swan" install add clock -o panel >/dev/null 2>&1
"$swan" install add plain -o bare >/dev/null 2>&1
"$swan" install add macro >out2 2>&1
grep -q 'no \.name in .*macro\.c' out2
"$swan" install add quoted >/dev/null 2>&1
grep -qx 'Icon=swan-panel' "$apps/swan-panel.desktop"
grep -qx 'StartupWMClass=Clock Test' "$apps/swan-panel.desktop"
grep -qx 'StartupWMClass=bare' "$apps/swan-bare.desktop"
grep -qx 'StartupWMClass=macro' "$apps/swan-macro.desktop"
# Quotes are plain in a menu entry, and a backslash is written as two, as in C.
grep -qxF 'Name=The "C:\\" clock' "$apps/swan-quoted.desktop"
grep -qxF 'StartupWMClass=The "C:\\" clock' "$apps/swan-quoted.desktop"
if command -v desktop-file-validate >/dev/null 2>&1; then
	desktop-file-validate "$apps"/swan-*.desktop
fi
for app in panel bare macro quoted; do "$swan" install rm $app >/dev/null 2>&1; done

# ls lists what is installed, from the app menu entries.
"$swan" install ls >ls.out
grep -q '^clock  *Clock Test ' ls.out
grep -q '^plain  *plain ' ls.out

# Installing again keeps the app's settings.
prefs=$HOME/.config
mkdir -p "$prefs/clock" "$prefs/plain"
echo 'places = 5' >"$prefs/clock/clock.toml"
echo 'places = 6' >"$prefs/plain/plain.toml"
"$swan" install add clock >out 2>&1
grep -qx 'places = 5' "$prefs/clock/clock.toml"

# update is add for what is installed, under its installed name.
grep -q 'exec-once' out
"$swan" install update clock >out 2>&1
grep -q 'updated ~/.local/bin/clock' out
if grep -q 'exec-once' out; then exit 1; fi
grep -qx 'places = 5' "$prefs/clock/clock.toml"
if "$swan" install update clock -o panel >out 2>&1; then exit 1; fi
grep -q "panel isn't installed. To install it: swan install add clock -o panel" out
[ ! -e "$bin/panel" ]
rm "$bin/plain"
if "$swan" install update plain >out 2>&1; then exit 1; fi
grep -q 'swan install add plain$' out
"$swan" install add plain >/dev/null 2>&1

# A dock stays out of the app menu, but not out of ls. The entry follows the app.
cat >bar.c <<'C'
#include "swan.h"

static void start(sw_io *io, void *data) {
    (void)data;
    sw_dock(io, SW_DOCK_TOP);
}

int main(void) {
    sw_app app = {
        .name = "Bar",
        .start = start,
    };
    return sw_run(&app);
}
C
"$swan" install add bar >out 2>&1
grep -q "bar is a dock, so it isn't in the app menu" out
grep -qx 'NoDisplay=true' "$apps/swan-bar.desktop"
"$swan" install ls | grep -q '^bar .*(dock)$'
if "$swan" install ls | grep '^clock ' | grep -q dock; then exit 1; fi
if grep -q NoDisplay "$desk"; then exit 1; fi
sed -i 's/sw_dock(io, SW_DOCK_TOP);/(void)io;/' bar.c
"$swan" install update bar >/dev/null 2>&1
if grep -q NoDisplay "$apps/swan-bar.desktop"; then exit 1; fi
"$swan" install rm bar >/dev/null 2>&1

# rm removes only swan's files for the app, and says that it keeps the settings.
echo keep >"$apps/other.desktop"
"$swan" install rm clock >out 2>&1
[ ! -e "$bin/clock" ] && [ ! -e "$desk" ] && [ ! -e "$icons/swan-clock.svg" ]
grep -q 'kept its settings in ~/.config/clock/clock.toml' out
[ -f "$prefs/clock/clock.toml" ]
[ -x "$bin/plain" ]
[ -f "$apps/other.desktop" ]
if "$swan" install rm clock >/dev/null 2>&1; then exit 1; fi
if "$swan" install rm ../plain >/dev/null 2>&1; then exit 1; fi
if "$swan" install rm >/dev/null 2>&1; then exit 1; fi
"$swan" install ls | grep -q '^plain '
! "$swan" install ls | grep -q '^clock '

# --purge removes the settings, also once the app is gone, and nothing else: another
# program may use the folder. A relative XDG_CONFIG_HOME counts for nothing, as in the
# library.
echo theirs >"$prefs/clock/other"
XDG_CONFIG_HOME=relative "$swan" install rm clock --purge >/dev/null 2>&1
[ ! -e "$prefs/clock/clock.toml" ] && [ -f "$prefs/clock/other" ] && [ -f "$prefs/plain/plain.toml" ]
if "$swan" install rm clock --purge >/dev/null 2>&1; then exit 1; fi
if "$swan" install rm clock plain >/dev/null 2>&1; then exit 1; fi
if "$swan" install rm --purge >/dev/null 2>&1; then exit 1; fi
mkdir -p "$dir/config/plain"
echo 'places = 7' >"$dir/config/plain/plain.toml"
XDG_CONFIG_HOME=$dir/config "$swan" install rm --purge plain >/dev/null 2>&1
[ ! -e "$dir/config/plain" ] && [ -d "$dir/config" ] && [ -f "$prefs/plain/plain.toml" ]
"$swan" install add plain >/dev/null 2>&1

# A bare name, the old form, and the old uninstall command are refused.
if "$swan" install plain >/dev/null 2>&1; then exit 1; fi
if "$swan" uninstall plain >/dev/null 2>&1; then exit 1; fi

# The old flag is gone.
if "$swan" install add plain --desktop >/dev/null 2>&1; then exit 1; fi

echo 'cli-install: ok'
