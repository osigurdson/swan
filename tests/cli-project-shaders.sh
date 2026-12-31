#!/bin/sh
# Shaders in a swan init --project --gpu folder, built with make and without
# the swan command. Requires slangc and Vulkan 1.1.
set -eu
repo=$PWD
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
export HOME="$dir/home" XDG_DATA_HOME="$dir/share" XDG_CACHE_HOME="$dir/cache"
unset SWAN_SHOT_SCALE SWAN_THEME
mkdir -p "$HOME" "$dir/app"
cd "$dir/app"
# An installed swan, as make install lays it out.
make -s -C "$repo" --no-print-directory dist
mkdir -p "$XDG_DATA_HOME/swan"
cp -R "$repo/.build/dist" "$XDG_DATA_HOME/swan/0.1"
cp "$repo/showcase/glow.c" main.c
cp "$repo/examples/blink.c" .
"$repo/cli/swan" init --project --no-git --gpu >out 2>&1 || { cat out; exit 1; }

make CFLAGS=-Werror >out 2>&1 || { cat out; exit 1; }
# Vulkan is loaded when it is needed.
if readelf -d app blink | grep -q libvulkan; then exit 1; fi
if grep -q libvulkan blink; then exit 1; fi
grep -q libvulkan app
# Nothing changed, so nothing rebuilds.
make CFLAGS=-Werror >out 2>&1
if grep -q -e shaders.py -e ' -o ' out; then cat out; exit 1; fi
SWAN_SHOT=inline.png ./app

# The same picture as swan build gives.
mkdir "$dir/folder"
cp main.c "$dir/folder/glow.c"
printf '%s\n' "$repo" >"$dir/folder/.swan-local"
(cd "$dir/folder" && "$repo/cli/swan" build glow >out 2>&1 && SWAN_SHOT=glow.png ./glow)
cmp inline.png "$dir/folder/glow.png"

# An external shader rebuilds the app when it changes.
mkdir shaders
sed -n '/float4 main/,/^[[:space:]]*}/p' main.c >shaders/glow.slang
sed -i '/^SW_SHADER(/,/^);/c\
SW_SHADER_FILE(glow, "shaders/glow.slang");' main.c
make app >out 2>&1 || { cat out; exit 1; }
SWAN_SHOT=external.png ./app
cmp inline.png external.png
cp shaders/glow.slang good.slang.bak
sed -i 's/f.theme.glow/f.missing/' shaders/glow.slang
if make app >out 2>&1; then exit 1; fi
grep -q 'glow.slang' out
# Still an error the second time, not a half-written file taken as built.
if make app >out 2>&1; then exit 1; fi
mv good.slang.bak shaders/glow.slang
make DEBUG=1 app >out 2>&1 || { cat out; exit 1; }
make clean >/dev/null
[ ! -e .build/gpu ]
echo 'cli-project-shaders: ok'
