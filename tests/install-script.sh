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
cp .build/release/swan-"$version"-linux.tar.gz .build/release/SHA256SUMS "$releases/"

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
[ -f "$data/swan.h" ] && [ -f "$data/swan.c" ] && [ -f "$data/VERSION" ]
[ ! -e "$data/lib" ]
"$installed" version | grep -q "swan CLI $version"

# A second install replaces the same version rather than adding another.
sh "$repo/install.sh" >"$dir/out" 2>&1 || { cat "$dir/out"; exit 1; }
[ "$(ls "$dir/prefix/share/swan" | wc -l)" = 1 ]

# In a home folder of its own, the library is compiled as part of the install. Without a
# compiler it still installs. Root installs to /usr/local, so not then.
if [ "$(id -u)" != 0 ]; then
	(
		unset SWAN_PREFIX
		CC=missing-compiler sh "$repo/install.sh" >"$dir/out" 2>&1 || { cat "$dir/out"; exit 1; }
		grep -q "the first build will" "$dir/out"
		[ -x "$HOME/.local/bin/swan" ] && [ ! -e "$dir/cache/swan/$version" ]
		sh "$repo/install.sh" >"$dir/out" 2>&1 || { cat "$dir/out"; exit 1; }
		if grep -q "the first build will" "$dir/out"; then cat "$dir/out"; exit 1; fi
		[ -f "$dir/cache/swan/$version/swan.o" ]

		# As in curl ... | sh, where stdin is the script. A home that is new, and a compiler
		# that writes down what it compiles.
		export HOME="$dir/new" XDG_DATA_HOME="$dir/new/.local/share" XDG_CACHE_HOME="$dir/new/.cache"
		mkdir "$HOME"
		printf '#!/bin/sh\necho "$*" >>"%s"\nexec cc "$@"\n' "$dir/compiled" >"$dir/cc"
		chmod +x "$dir/cc"
		export CC="$dir/cc"

		# Stopped halfway: no compiler goes on, and nothing half made stays behind. The
		# install after it starts afresh, as no lock is held.
		started() { # the processes of this test that are called one of these
			for p in /proc/[0-9]*; do
				read -r name 2>/dev/null <"$p/comm" || continue
				case $name in swan | cc | cc1 | as | make) ;; *) continue ;; esac
				! tr '\0' '\n' 2>/dev/null <"$p/environ" | grep -qxF "HOME=$HOME" || echo "$name"
			done
		}
		until_started() { # yes, or no more
			for i in $(seq 1 200); do
				now=$(started)
				case $1 in
				yes) ! echo "$now" | grep -qx cc1 || return 0 ;;
				no) [ -n "$now" ] || return 0 ;;
				esac
				sleep .05
			done
			echo "waited for compilers ($1), and there is: $now"
			cat "$dir/out"
			exit 1
		}
		stopped() {
			until_started yes
			kill "-$1" "$2"
			! wait "$2" 2>/dev/null || { echo "$3 went on after SIG$1"; exit 1; }
			until_started no
			left=$(find "$XDG_CACHE_HOME" -type f ! -name '.*lock')
			[ -z "$left" ] || { echo "$3 left $left"; exit 1; }
		}
		sh <"$repo/install.sh" >"$dir/out" 2>&1 &
		stopped TERM $! install.sh
		swan=$HOME/.local/bin/swan
		for signal in TERM HUP INT; do
			# A shell starts these with SIGINT ignored, which swan respects.
			env --default-signal=INT "$swan" _prepare "$XDG_DATA_HOME/swan/$series" >"$dir/out" 2>&1 &
			stopped "$signal" $! "swan _prepare"
		done
		mkdir "$dir/half"
		cp "$repo/cli/templates/starter.c" "$dir/half/app.c"
		echo "$version" >"$dir/half/.swan-version"
		(cd "$dir/half" && exec "$swan" build) >"$dir/out" 2>&1 &
		stopped TERM $! "swan build"

		sh <"$repo/install.sh" >"$dir/out" 2>&1 || { cat "$dir/out"; exit 1; }
		grep -q "compiled .* (4 of 4)" "$dir/out"
		tail -n1 "$dir/out" | grep -q "swan doctor"
		# The first of each compiles the app, and nothing of swan's.
		first() {
			grep -q "$1" "$dir/compiled" || { echo "$1 wasn't compiled"; exit 1; }
			if grep -e 'swan\.c' -e hot-host "$dir/compiled"; then exit 1; fi
			: >"$dir/compiled"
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
		for i in $(seq 1 600); do
			! grep -q '^watching\|── the app exited' "$dir/out" || break
			sleep .05
		done
		first app.c
		# And so does a save.
		echo '/* saved */' >>app.c
		for i in $(seq 1 600); do
			! grep -q '^── hot rebuilt' "$dir/out" || break
			sleep .05
		done
		kill "$watch"
		wait "$watch" || :
		first app.c
		grep -q watching "$dir/out"
		"$swan" init --project "$dir/own" >"$dir/out" 2>&1
		cd "$dir/own"
		"$swan" build >"$dir/out" 2>&1
		first main.c
	)
fi
# With SWAN_PREFIX, for someone else to use, nothing is compiled.
if grep -q compiling "$dir/out" && [ "$(id -u)" = 0 ]; then exit 1; fi

# A corrupted archive must not be installed over the good one.
rm -rf "$installed" "$data"
printf 'x' >>"$releases/swan-$version-linux.tar.gz"
if sh "$repo/install.sh" >"$dir/out" 2>&1; then
	echo "install.sh installed a corrupted archive"
	exit 1
fi
grep -q "checksum mismatch" "$dir/out"
[ ! -e "$installed" ]
echo "install-script: ok"
