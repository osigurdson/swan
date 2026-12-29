#!/bin/sh
# swan run --watch without a window: rebuilding, errors, and that nothing is left running.
# Also builds side by side, and names that a shell would trip over.
set -eu
repo=$PWD
swan=$repo/cli/swan
dir=$(mktemp -d)
watch=
trap '[ -z "$watch" ] || kill "$watch" 2>/dev/null || :; rm -rf "$dir"' EXIT
export HOME="$dir/home" XDG_CACHE_HOME="$dir/cache" XDG_CONFIG_HOME="$dir/config" XDG_STATE_HOME="$dir/state"
# There is no display in here, so that no app can open a window on this desktop.
unset WAYLAND_DISPLAY WAYLAND_SOCKET DISPLAY DBUS_SESSION_BUS_ADDRESS
export XDG_RUNTIME_DIR="$dir"
proj="$dir/it's \"a\" \$(test)"
mkdir "$HOME" "$proj"
cd "$proj"
printf '%s\n' "$repo" >.swan-local
fail() {
	echo "cli-watch: $1" >&2
	cat log >&2
	exit 1
}

# Several at once in one folder. None may see another's half-written files.
app() { printf '#include <stdio.h>\nint main(void) { return puts("%s") < 0; }\n' "$1"; }
app one >one.c
app two >"two words.c"
pids=
for name in one 'two words' one 'two words'; do
	"$swan" build "$name" >>log 2>&1 &
	pids="$pids $!"
done
for pid in $pids; do wait "$pid" || fail 'a build beside others failed'; done
[ "$(./one)" = one ]
[ "$("./two words")" = two ]
python3 -c 'import json, shlex
for f in json.load(open(".build/compile_commands.json")):
    assert shlex.split(f["command"])[-1] == f["file"], f' || fail 'compile_commands.json'
if CC=missing "$swan" build one >log 2>&1; then fail 'built without a compiler'; fi
grep -q 'no C compiler called missing' log || fail 'no word about the compiler'
if [ "$(id -u)" != 0 ]; then
	mkdir locked
	cp one.c .swan-local locked
	chmod a-w locked
	if (cd locked && "$swan" build) >log 2>&1; then fail 'built in a read-only folder'; fi
	chmod u+w locked
	grep -q "can't make .*locked/.build" log || fail 'no word about the folder'
fi

waits() { # TEXT, or a pid that is to go
	for i in $(seq 1 600); do
		case $1 in
		[0-9]*) kill -0 "$1" 2>/dev/null || return 0 ;;
		*) ! grep -q -e "$1" log || return 0 ;;
		esac
		sleep .05
	done
	fail "waited for: $1"
}
live() {
	cat <<C
#include "sub/part.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#ifdef __SANITIZE_ADDRESS__
#error with sanitizers
#endif
int main(int argc, char **argv) {
    fprintf(stderr, "version $1 part %d pid %d %s\n", PART, getpid(), argv[argc - 1]);
    $2
}
C
}
mkdir sub
echo '#define PART 1' >sub/part.h
live 1 'for (;;) pause();' >live.c
# A shell starts these with SIGINT ignored, which swan respects.
env --default-signal=INT "$swan" run live --watch -- 'last one' >log 2>&1 &
watch=$!
waits 'version 1 part 1 pid [0-9]* last one'
waits 'watching'
first=$(sed -n 's/^version 1 .*pid \([0-9]*\).*/\1/p' log)
live 2 'for (;;) pause();' >live.c
waits 'rebuilt in'
waits 'version 2 part 1'
waits "$first"
# A header that a new file replaces, a mistake, and another app in the folder.
echo '#define PART 2' >sub/new
mv sub/new sub/part.h
waits 'version 2 part 2'
echo 'int main(void) { return x; }' >live.c
waits 'build failed; still running the previous version'
app three >one.c
live 3 'return 3;' >live.c
waits 'the app exited with status 3; waiting for changes'
[ "$(grep -c '── rebuilt in' log)" = 3 ] || fail 'the wrong number of builds'
# Without sanitizers a crash is still reported.
live 4 'abort();' >live.c
waits 'the app crashed: Aborted. .*without --watch, or with --sanitize'
waits 'the app exited with status 134; waiting for changes'
# A new folder, with a header in it.
mkdir more
echo '#define MORE' >more/more.h
sed -i 's/version 4/version 5/; s/abort();/for (;;) pause();/' live.c
waits 'version 5'
last=$(sed -n 's/^version 5 .*pid \([0-9]*\).*/\1/p' log)
kill -INT "$watch"
code=0
wait "$watch" || code=$?
watch=
[ "$code" = 130 ] || fail "Ctrl+C gave $code"
! kill -0 "$last" 2>/dev/null || fail 'the app is still running'
# With --sanitize they are back, and so they are without --watch.
live 1 'return 0;' >live.c
for flags in '--watch --sanitize' ''; do
	# shellcheck disable=SC2086
	if timeout 60 "$swan" run live $flags >log 2>&1; then fail "no sanitizers: $flags"; fi
	grep -q 'error with sanitizers' log || fail "no sanitizers: $flags"
done

# Pictures are found in the project's folder, from a folder inside it too, and a changed one
# is noticed. First in the program, then with --watch, where it is a path.
mkdir -p art inner
printf 'first' >art/logo.png
cat >pic.c <<'C'
#include "swan.h"
#include <stdio.h>
SW_IMAGE(logo,
         "art/logo.png");
static void draw(sw_ui *ui, void *state) {
    (void)state;
    sw_img(ui, logo);
}
int main(void) {
    char text[16] = "";
    if (logo.path) {
        FILE *file = fopen(logo.path, "r");
        if (file && !fgets(text, sizeof text, file))
            return 1;
    } else {
        snprintf(text, sizeof text, "%.*s", (int)(logo.end - logo.data), (const char *)logo.data);
    }
    fprintf(stderr, "%s %s\n", logo.path ? "file" : "inside", text);
    if (getenv("NO_WINDOW"))
        return 0;
    return sw_run(&(sw_app){ .name = "pic", .draw = draw });
}
C
sed -i '1a #include <stdlib.h>' pic.c
for from in . inner; do
	(cd "$from" && "$swan" build pic) >log 2>&1 || fail "no picture from $from"
	[ "$(NO_WINDOW=1 ./pic 2>&1)" = 'inside first' ] || fail "another picture from $from"
	printf 'first' >art/logo.png
	(cd "$from" && exec env --default-signal=INT "$swan" run pic --watch) >log 2>&1 &
	watch=$!
	waits '^file first'
	waits '^── the app exited'
	printf 'second' >art/new
	mv art/new art/logo.png
	waits '^── hot rebuilt'
	waits '^file second'
	kill -INT "$watch"
	wait "$watch" || :
	watch=
	printf 'first' >art/logo.png
done
echo 'cli-watch: ok'
