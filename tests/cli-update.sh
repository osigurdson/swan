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

# init and its first build need the library: don't compile it for each version here.
mkdir -p "$XDG_CACHE_HOME/swan/$version"
cp "$lib/VERSION" "$XDG_CACHE_HOME/swan/$version/"
: >"$XDG_CACHE_HOME/swan/$version/swan.o"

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
[ ! -e swan.h.old ]
tail -n1 swan.c.old | grep -q mine
unchanged
printf '/* mine too */\n' >>swan.c
fails init --update
tail -n1 swan.c | grep -q 'mine too'

echo 'cli-update: ok'
