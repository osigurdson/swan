#!/bin/sh
# Packages this checkout as a release: swan-VERSION-linux.tar.gz, with the swan command
# compiled for each processor and the library files `make install` would put in
# share/swan/VERSION (no lib/, which the install builds on demand). Writes the archive and
# SHA256SUMS to .build/release/.
#
# The swan commands are static, so they run on any Linux, whatever its C library. For
# aarch64 on x86_64, and the other way round, it needs a cross-compiler. Without one the
# archive has only this computer's, unless SWAN_RELEASE_ALL is set, as for a real release.
set -eu
cd "$(dirname "$0")/.."

# make package passes the version, from the newest tag or SWAN_VERSION.
version=${SWAN_VERSION:-}
[ -n "$version" ] || { echo "package-release: run it with make package" >&2; exit 1; }

out=.build/release
stage=$out/stage
name=swan-$version-linux.tar.gz
rm -rf "$out"
mkdir -p "$stage/share/swan/$version"

make --no-print-directory dist
cp -R .build/dist/. "$stage/share/swan/$version/"
rm -rf "$stage/share/swan/$version/lib"

commands=
for arch in x86_64 aarch64; do
	cc=$arch-linux-gnu-gcc
	[ "$(uname -m)" != $arch ] || cc=${CC:-cc}
	if ! command -v "${cc%% *}" >/dev/null 2>&1; then
		echo "package-release: no $cc, so there is no swan for $arch in this archive" >&2
		[ -z "${SWAN_RELEASE_ALL:-}" ] || exit 1
		continue
	fi
	CC=$cc sh cli/build.sh "$stage/swan-$arch" "$version" -static
	chmod 755 "$stage/swan-$arch"
	commands="$commands swan-$arch"
done

# Sorted names, owner 0 and fixed mtimes, so the same commit gives the same archive.
# shellcheck disable=SC2086 # the names have no spaces
tar --sort=name --owner=0 --group=0 --numeric-owner --mtime='@0' \
	-C "$stage" -czf "$out/$name" $commands share
rm -rf "$stage"
(cd "$out" && sha256sum "$name" >SHA256SUMS)
echo "packaged $out/$name"
