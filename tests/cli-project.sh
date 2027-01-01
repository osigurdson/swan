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
# The library comes compiled, with the notices that whoever passes it on has to keep.
if grep -q -e '-o .build/swan.o' out; then cat out; exit 1; fi
grep -q 'SIL OPEN FONT LICENSE' swan-licenses.txt

# An app is built again for a changed picture, wherever it is, and not otherwise.
mkdir art
echo one >art/logo.png
cp main.c before.c
echo 'SW_IMAGE(logo, "art/logo.png");' >>main.c
make >/dev/null 2>&1
make >out
if grep -q -e '-o app' out; then cat out; exit 1; fi
echo two >art/logo.png
make >out 2>&1
grep -q -e '-o app' out || { cat out; exit 1; }
mv before.c main.c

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

# Swan's code style, which main.c is in. Formatting everything leaves the library alone.
sed '$d' .clang-format | cmp "$repo/.clang-format" -
if command -v clang-format >/dev/null && [ "$(clang-format --version | sed 's/.*version \([0-9]*\).*/\1/')" -ge 18 ]; then
	clang-format --dry-run --Werror main.c
	cksum ./*.h swan.o swan-gpu/* >before
	clang-format -i ./*.c ./*.h swan-gpu/*.c swan-gpu/*.h
	cksum ./*.h swan.o swan-gpu/* | cmp - before
fi
# A style of one's own is kept, here or in a folder above, and named only if it
# doesn't know swan's blocks.
mkdir -p ../styled/app ../plain
echo 'BasedOnStyle: GNU' >../styled/.clang-format
"$swan" init ../styled/app >out 2>&1
[ ! -e ../styled/app/.clang-format ]
grep -q 'kept your code style in .*styled/.clang-format' out
"$swan" init ../plain >out 2>&1
sed '$d' ../plain/.clang-format | cmp "$repo/.clang-format" -
[ ! -e ../plain/.clang-format-ignore ]
"$swan" init ../plain >out 2>&1
if grep -q 'code style' out; then cat out; exit 1; fi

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
