#!/bin/sh
# install.sh against a local copy of the release: the install, a reinstall, and a bad checksum.
# The archive comes from `make package`, so it needs the build tools `make test` does.
set -eu
repo=$PWD
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
version=$(sed -n 's/^SWAN_VERSION := //p' Makefile)

make --no-print-directory package >/dev/null
releases=$dir/releases/v$version
mkdir -p "$releases"
cp .build/release/swan-"$version"-linux.tar.gz .build/release/SHA256SUMS "$releases/"

export HOME=$dir/home XDG_DATA_HOME=$dir/home/.local/share XDG_CACHE_HOME=$dir/cache
mkdir -p "$HOME"
# SWAN_PREFIX keeps the test off the real prefix, which is /usr/local when run as root.
export SWAN_RELEASE_BASE=file://$dir/releases SWAN_VERSION=$version SWAN_PREFIX=$dir/prefix
installed=$dir/prefix/bin/swan
series=0.$(printf '%s' "$version" | cut -d. -f2)
data=$dir/prefix/share/swan/$series

sh "$repo/install.sh" >"$dir/out" 2>&1 || { cat "$dir/out"; exit 1; }
[ -x "$installed" ]
[ -f "$data/swan.h" ] && [ -f "$data/swan.c" ] && [ -f "$data/VERSION" ]
[ ! -e "$data/lib" ]
"$installed" version | grep -q "swan CLI $version"

# A second install replaces the same version rather than adding another.
sh "$repo/install.sh" >"$dir/out" 2>&1 || { cat "$dir/out"; exit 1; }
[ "$(ls "$dir/prefix/share/swan" | wc -l)" = 1 ]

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
