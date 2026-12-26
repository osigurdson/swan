#!/bin/sh
# swan init --project with and without --gpu: which files it copies, and that
# plain apps build with make either way. Doesn't need slangc or Vulkan.
set -eu
repo=$PWD
swan=$repo/cli/swan
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
export HOME="$dir/home" XDG_DATA_HOME="$dir/share" XDG_CACHE_HOME="$dir/cache"
mkdir -p "$HOME" "$dir/app"
cd "$dir/app"
# An installed swan, as make install lays it out.
make -s -C "$repo" --no-print-directory dist
mkdir -p "$XDG_DATA_HOME/swan"
cp -R "$repo/.build/dist" "$XDG_DATA_HOME/swan/0.1"

if "$swan" init --gpu >out 2>&1; then exit 1; fi
grep -q -- '--gpu goes with --project' out

"$swan" init --project --no-git >out 2>&1 || { cat out; exit 1; }
[ ! -e swan-gpu ]
if grep -q SW_SHADER out; then cat out; exit 1; fi
make >out 2>&1 || { cat out; exit 1; }
[ -x app ]

# Adding it later: the Makefile already looks for the folder.
"$swan" init --project --no-git --gpu >out 2>&1 || { cat out; exit 1; }
if grep -q "doesn't build shaders" out; then exit 1; fi
for f in gpu.mk shaders.py colors.slang shader-runtime.c shader-runtime.h shader-present.h; do
	cmp "$repo/cli/templates/$f" "swan-gpu/$f"
done
# A project without shaders builds no shader code and doesn't link Vulkan.
make clean >/dev/null
make >out 2>&1 || { cat out; exit 1; }
if grep -q -e vulkan -e shaders.py out; then exit 1; fi

# The runtime must match the project's swan.h.
rm -r swan-gpu
echo '/* older */' >>swan.h
if "$swan" init --project --no-git --gpu >out 2>&1; then exit 1; fi
grep -q 'from another version' out
[ ! -e swan-gpu ]

# An app with shaders but no --gpu gets told about it.
echo '/* SW_SHADER */' >>main.c
"$swan" init --project --no-git >out 2>&1
grep -q 'swan init --project --gpu' out
echo 'cli-project: ok'
