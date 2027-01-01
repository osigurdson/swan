#!/bin/sh
# install.sh against a local copy of the release: the install, a reinstall, and a bad checksum.
# The archive comes from `make package`, so it needs the build tools `make test` does.
set -eu
repo=$PWD
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
version=$(make --no-print-directory -s print-version)

make --no-print-directory package >/dev/null
releases=$dir/releases/v$version
mkdir -p "$releases"
arch=$(uname -m)
archive=swan-$version-linux-$arch.tar.gz
cp ".build/release/$archive" .build/release/SHA256SUMS "$releases/"

export HOME=$dir/home XDG_DATA_HOME=$dir/home/.local/share XDG_CACHE_HOME=$dir/cache
mkdir -p "$HOME"
# There is no display in here, so that no app can open a window on this desktop.
unset WAYLAND_DISPLAY WAYLAND_SOCKET DISPLAY DBUS_SESSION_BUS_ADDRESS
export XDG_RUNTIME_DIR="$dir"
# SWAN_PREFIX keeps the test off the real prefix, which is /usr/local when run as root.
export SWAN_RELEASE_BASE=file://$dir/releases SWAN_VERSION=$version SWAN_PREFIX=$dir/prefix
installed=$dir/prefix/bin/swan
series=${version%.*}
data=$dir/prefix/share/swan/$series

sh "$repo/install.sh" >"$dir/out" 2>&1 || { cat "$dir/out"; exit 1; }
[ -x "$installed" ]
[ -f "$data/swan.h" ] && [ -f "$data/lib/swan.o" ] && [ -f "$data/VERSION" ]
# Sources to read, and swan.c for projects of their own. None of it is to be changed here.
[ -f "$data/src/core/ui.c" ] && [ -f "$data/swan.c" ]
writable=$(find "$data/src" "$data/lib" "$data"/*.[ch] -type f -perm /222)
[ -z "$writable" ] || { echo "can be changed by accident: $writable"; exit 1; }
"$installed" version | grep -q "swan CLI $version"

# A second install replaces the same version rather than adding another.
sh "$repo/install.sh" >"$dir/out" 2>&1 || { cat "$dir/out"; exit 1; }
[ "$(ls "$dir/prefix/share/swan" | wc -l)" = 1 ]

# In a home folder of its own, the install also links the windows of --watch, as that shows
# whether the library fits. Without a compiler it still installs. Root installs to
# /usr/local, so not then: tests/released.sh does all this as a new user.
if [ "$(id -u)" != 0 ]; then
	(
		unset SWAN_PREFIX
		CC=missing-compiler sh "$repo/install.sh" >"$dir/out" 2>&1 || { cat "$dir/out"; exit 1; }
		grep -q "something that building apps needs is missing" "$dir/out"
		[ -x "$HOME/.local/bin/swan" ]

		# As in curl ... | sh, where stdin is the script. A home that is new, and a compiler
		# that writes down what it compiles.
		export HOME="$dir/new" XDG_DATA_HOME="$dir/new/.local/share" XDG_CACHE_HOME="$dir/new/.cache"
		mkdir "$HOME"
		printf '#!/bin/sh\necho "$*" >>"%s"\nexec cc "$@"\n' "$dir/compiled" >"$dir/cc"
		chmod +x "$dir/cc"
		export CC="$dir/cc"
		swan=$HOME/.local/bin/swan
		# What 0.1.7 compiled and kept is of no use any more.
		mkdir -p "$XDG_CACHE_HOME/swan/0.1.7"
		sh <"$repo/install.sh" >"$dir/out" 2>&1 || { cat "$dir/out"; exit 1; }
		if grep "missing\|doesn't fit" "$dir/out"; then exit 1; fi
		[ ! -e "$XDG_CACHE_HOME/swan/0.1.7" ]
		[ "$(ls "$XDG_CACHE_HOME/swan/watch" | grep -c '^host-')" = 2 ]
		tail -n1 "$dir/out" | grep -q "swan doctor"

		# The first of each compiles the app, and nothing of swan's.
		first() {
			grep -q "$1" "$dir/compiled" || { echo "$1 wasn't compiled"; cat "$dir/out"; exit 1; }
			if grep -e 'swan[a-z-]*\.c' -e hot-host "$dir/compiled"; then exit 1; fi
			: >"$dir/compiled"
		}
		says() {
			for i in $(seq 1 600); do
				! grep -q "$1" "$dir/out" || return 0
				sleep .05
			done
			echo "waited for: $1"
			cat "$dir/out"
			exit 1
		}
		: >"$dir/compiled"
		"$swan" init "$dir/app" >"$dir/out" 2>&1
		cd "$dir/app"
		"$swan" build >"$dir/out" 2>&1
		first app.c
		"$swan" run >"$dir/out" 2>&1 || :
		first app.c
		"$swan" run --watch >"$dir/out" 2>&1 &
		watch=$!
		says '^watching\|── the app exited'
		first app.c
		# And so does a save.
		echo '/* saved */' >>app.c
		says '^── hot rebuilt'
		kill "$watch"
		wait "$watch" || :
		first app.c
		grep -q watching "$dir/out"
		"$swan" init --project "$dir/own" >"$dir/out" 2>&1
		cd "$dir/own"
		"$swan" build >"$dir/out" 2>&1
		first main.c

		# A library that this computer's can't link: made to ask for a C library that
		# doesn't exist yet. In plain words, and not what the linker said.
		unset CC
		objcopy --redefine-sym memfd_create=swan_no_such_call \
			"$XDG_DATA_HOME/swan/$series/lib/swan.o" "$dir/odd.o"
		if ! cmp -s "$dir/odd.o" "$XDG_DATA_HOME/swan/$series/lib/swan.o"; then
			mv -f "$dir/odd.o" "$XDG_DATA_HOME/swan/$series/lib/swan.o"
			cd "$dir/app"
			if "$swan" build >"$dir/out" 2>&1; then echo "linked a library that doesn't fit"; exit 1; fi
			grep -q "doesn't fit this computer" "$dir/out" || { cat "$dir/out"; exit 1; }
			if grep "undefined reference" "$dir/out"; then exit 1; fi
		fi
	)
fi

# A release for another kind of processor: says so, and how to get swan anyway.
mv "$releases/SHA256SUMS" "$dir/sums"
sed "s/-$arch\./-pdp11./" "$dir/sums" >"$releases/SHA256SUMS"
if sh "$repo/install.sh" >"$dir/out" 2>&1; then
	echo "install.sh installed a release for another processor"
	exit 1
fi
grep -q "isn't compiled for $arch" "$dir/out"
mv "$dir/sums" "$releases/SHA256SUMS"

# A corrupted archive must not be installed over the good one.
rm -rf "$installed" "$data"
printf 'x' >>"$releases/$archive"
if sh "$repo/install.sh" >"$dir/out" 2>&1; then
	echo "install.sh installed a corrupted archive"
	exit 1
fi
grep -q "checksum mismatch" "$dir/out"
[ ! -e "$installed" ]
echo "install-script: ok"
