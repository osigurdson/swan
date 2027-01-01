#!/bin/sh
# swan init --update: what it replaces, what it keeps, and that a second run changes
# nothing. The installed swan here is a copy whose files are changed as a new version would.
set -eu
repo=$PWD
swan=$repo/cli/swan
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
export HOME="$dir/home" XDG_DATA_HOME="$dir/share" XDG_CACHE_HOME="$dir/cache"
export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_SYSTEM=/dev/null
mkdir -p "$HOME" "$XDG_DATA_HOME/swan"
make -s -C "$repo" --no-print-directory dist
lib=$XDG_DATA_HOME/swan/0.1
cp -R "$repo/.build/dist" "$lib"
# A version of its own: a checkout without tags, as in CI, builds 0.0.0.
version=0.1.7
sed -i "s/^version=.*/version=$version/" "$lib/VERSION"

fails() {
	if "$swan" "$@" >"$dir/out" 2>&1; then cat "$dir/out"; exit 1; fi
}
works() {
	"$swan" "$@" >"$dir/out" 2>&1 || { cat "$dir/out"; exit 1; }
}
# Everything in a new project is new.
all_new() {
	if grep -q 'another version' "$dir/out"; then cat "$dir/out"; exit 1; fi
}
sums() { find . -type f ! -path './.git/*' ! -path './.build/*' -exec cksum {} + | sort; }
unchanged() {
	sums >"$dir/before"
	works init --update
	sums | cmp "$dir/before" -
}

mkdir "$dir/empty"
cd "$dir/empty"
fails init --update
grep -q "isn't a swan project yet" "$dir/out"
[ -z "$(ls -A)" ]
fails init --update --project
fails init "$dir/missing" --update
[ ! -e "$dir/missing" ]

mkdir "$dir/here"
cd "$dir/here"
works init
all_new
cd "$dir"
works init named
all_new
[ -f named/named.c ]
works init "$dir/app"
all_new
cd "$dir/app"
unchanged
grep -q 'is up to date' "$dir/out"
works init
all_new

# A new version: plain init says so, and --update replaces what wasn't edited.
echo 'A new line.' >>"$lib/templates/agents-folder.md"
echo '# A new line.' >>"$lib/templates/clang-format"
works init
grep -q 'another version of swan: AGENTS.md .clang-format' "$dir/out"
if grep -q 'A new line' AGENTS.md .clang-format; then exit 1; fi
echo 0.1.0 >.swan-version
works init --update
grep -q 'updated in .*: AGENTS.md .clang-format .swan-version' "$dir/out"
grep -q 'A new line' AGENTS.md
grep -q 'A new line' .clang-format
[ "$(cat .swan-version)" = "$version" ]
unchanged

# An edited one stays, and the new one is beside it until it is used.
echo 'My rule.' >>AGENTS.md
unchanged # it is the current version, with something added
[ ! -e AGENTS.md.new ]
echo 'Yet another line.' >>"$lib/templates/agents-folder.md"
works init --update
grep -q 'kept your AGENTS.md' "$dir/out"
grep -q 'My rule' AGENTS.md
if grep -q 'My rule' AGENTS.md.new; then exit 1; fi
unchanged
mv AGENTS.md.new AGENTS.md
sed -i '1s/$/ Mine/' AGENTS.md
unchanged
[ ! -e AGENTS.md.new ]
echo 'Another line.' >>"$lib/templates/agents-folder.md"
works init --update
head -n1 AGENTS.md | grep -q 'Mine$'
grep -q 'Another line' AGENTS.md.new
# One that was deleted stays away.
rm AGENTS.md AGENTS.md.new
unchanged
[ ! -e AGENTS.md ]

# Never to an older version.
echo 9.0.0 >.swan-version
fails init --update
grep -q 'Update swan first' "$dir/out"
[ "$(cat .swan-version)" = 9.0.0 ]

# A project with its own library. Git keeps the old one, or it goes beside the new.
cp "$repo/.build/dist/templates/agents-project.md" "$lib/templates/"
mkdir "$dir/own"
cd "$dir/own"
works init --project
all_new
printf '/* old */\n' >>swan.h
git add -A
git -c user.name=t -c user.email=t@example.invalid commit -qm old
printf '/* mine */\n' >>swan.c
works init --update
cmp swan.h "$lib/swan.h"
cmp swan.c "$lib/swan.c"
[ ! -e swan.h.old ] && [ ! -e swan-system.h ]
tail -n1 swan.c.old | grep -q mine
unchanged
printf '/* mine too */\n' >>swan.c
fails init --update
tail -n1 swan.c | grep -q 'mine too'
# The swan.c that is installed is compiled already. One that isn't the same is compiled here.
mkdir "$dir/same"
cd "$dir/same"
works init --project --no-git
works build
if grep -q compiling "$dir/out"; then cat "$dir/out"; exit 1; fi
printf '/* mine */\n' >>swan.c
works build
grep -q "compiling this project's swan.c" "$dir/out"
works build
if grep -q compiling "$dir/out"; then cat "$dir/out"; exit 1; fi
SWAN_SHOT="$dir/same.png" ./same
[ -s "$dir/same.png" ]

# A project from 0.1.7, with a swan-system.h and the Makefile of then. --update leaves the
# Makefile as it is, and it builds as before.
mkdir "$dir/older-own"
cd "$dir/older-own"
works init --project --no-git
echo '/* of 0.1.7 */' >swan-system.h
printf '#include "swan-system.h"\n' | cat - main.c >main.new
mv main.new main.c
sed 's/^APPS := app/APPS := older-own/; s/^app_MAIN/older-own_MAIN/' "$repo/tests/project-0.1.7.mk" >Makefile
cp Makefile "$dir/makefile"
works init --update
cmp Makefile "$dir/makefile"
cmp swan-system.h "$lib/swan-system.h"
make -s >"$dir/out" 2>&1 || { cat "$dir/out"; exit 1; }
SWAN_SHOT="$dir/older.png" ./older-own
[ -s "$dir/older.png" ]

# An installed version from before swan came compiled, which the newest one's command can't use.
mkdir "$dir/older"
cd "$dir/older"
works init
mv "$lib/lib" "$lib/lib.gone"
fails build
grep -q 'has no compiled library' "$dir/out"
mv "$lib/lib.gone" "$lib/lib"

# A library that doesn't fit: for another processor, or a C library that lacks something.
# In words, and not only what the linker says.
unfit() { # TEXT
	fails build
	grep -q "doesn't fit this computer: $1" "$dir/out" || { cat "$dir/out"; exit 1; }
	if grep -q 'swan run\|isn.t in swan' "$dir/out"; then cat "$dir/out"; exit 1; fi
}
cp "$lib/lib/swan.o" "$dir/swan.o"
case $(uname -m) in x86_64) other='\267' name=aarch64 ;; *) other='\076' name=x86_64 ;; esac
chmod u+w "$lib/lib/swan.o"
printf "$other" | dd of="$lib/lib/swan.o" bs=1 seek=18 conv=notrunc 2>/dev/null
unfit "it is for $name, and cc here compiles for"
grep -q 'make -C swan install' "$dir/out"
echo 'int from_a_newer_libc(void); int sw_run(const void *app) { return !app || from_a_newer_libc(); }' >newer.c
cc -c -o swan.o newer.c
cp swan.o "$lib/lib/swan.o"
unfit "cc here can't link it"
grep -q 'Missing here: from_a_newer_libc' "$dir/out"
sed -i 's/^glibc=.*/glibc=99.1/' "$lib/VERSION"
cd "$dir/older"
unfit 'it needs glibc 99.1 or later, and this computer has glibc 2'

echo 'cli-update: ok'
