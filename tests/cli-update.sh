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
printf '/* mine */\n' >>swan-system.h
echo mine >>swan.o
works init --update
cmp swan.h "$lib/swan.h"
cmp swan.o "$lib/lib/swan.o"
[ ! -e swan.h.old ]
tail -n1 swan-system.h.old | grep -q mine
tail -n1 swan.o.old | grep -q mine
unchanged
printf '/* mine too */\n' >>swan-system.h
fails init --update
tail -n1 swan-system.h | grep -q 'mine too'
# The library is in git even where *.o is ignored everywhere.
echo '*.o' >"$dir/ignored"
git -c core.excludesFile="$dir/ignored" check-ignore -q --no-index other.o
if git -c core.excludesFile="$dir/ignored" check-ignore -q --no-index swan.o; then exit 1; fi

# A project from before swan came compiled, with its swan.c and a Makefile for that. It goes on working, and --update moves it over, its Makefile too.
old_project() {
	mkdir "$dir/$1"
	cd "$dir/$1"
	works init --project --no-git
	rm swan.o swan-licenses.txt
	# What 0.1.7 wrote for an app called app.
	{ echo '# Mine.'; sed "s/^APPS := app/APPS := $1/; s/^app_MAIN/$1_MAIN/" "$repo/tests/project-0.1.7.mk"; } >Makefile
	printf '#include "swan.h"\n#define main app_main\nint sw_run(const sw_app *app) { return app->width < 0; }\n' >swan.c
	: >.gitignore
}
old_project moved
# Enough of a library for an app that only runs.
printf '#include "swan.h"\nint main(void) { return sw_run(&(sw_app){ .width = 9 }); }\n' >main.c
"$swan" build >"$dir/out" 2>&1 || { cat "$dir/out"; exit 1; }
grep -q "using this project's swan.c" "$dir/out"
./moved
make -s >"$dir/out" 2>&1 || { cat "$dir/out"; exit 1; }
works init --update
grep -q 'swan.o has taken the place of swan.c, and the Makefile links it' "$dir/out"
cmp swan.o "$lib/lib/swan.o"
[ ! -e swan.c ] && [ -f swan.c.old ] && [ -f swan-licenses.txt ]
grep -qx '# Mine.' Makefile && grep -qx '!/swan.o' .gitignore
if grep 'swan\.c\|SWAN_CFLAGS\|DEPS_CFLAGS' Makefile; then exit 1; fi
unchanged
make -s >"$dir/out" 2>&1 || { cat "$dir/out"; exit 1; }
SWAN_SHOT="$dir/moved.png" ./moved
[ -s "$dir/moved.png" ]
# A Makefile that compiles it in another way is for its owner to change, and nothing else is.
old_project other
sed -i 's/^$(SWAN_OBJ): swan.c/.build\/my.o: swan.c/' Makefile
sums >"$dir/before"
fails init --update
grep -q 'compiles swan.c in its own way' "$dir/out"
sums | cmp "$dir/before" -

# An installed version from before then, which the newest one's command can't use.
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
cd "$dir/moved"
cp "$lib/lib/swan.o" swan.o
if make >"$dir/out" 2>&1; then exit 1; fi
grep -q 'swan.o is for another kind of processor' "$dir/out"
unfit "it is for $name"
grep -q 'swan init --update' "$dir/out"
echo 'int from_a_newer_libc(void); int sw_run(const void *app) { return !app || from_a_newer_libc(); }' >newer.c
cc -c -o swan.o newer.c
rm newer.c
if make >"$dir/out" 2>&1; then exit 1; fi
grep -q "swan.o doesn't fit this system" "$dir/out"
unfit 'it was compiled on a system that differs'
grep -q 'Missing here: from_a_newer_libc' "$dir/out"
cp swan.o "$lib/lib/swan.o"
sed -i 's/^glibc=.*/glibc=99.1/' "$lib/VERSION"
cd "$dir/older"
unfit 'it needs glibc 99.1 or later, and this computer has glibc 2'

echo 'cli-update: ok'
