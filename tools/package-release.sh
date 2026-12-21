#!/bin/sh
# Packages this checkout as a release: swan-VERSION-linux.tar.gz, with the swan command and the
# library files `make install` would put in share/swan/VERSION (no lib/, which the
# install builds on demand). Writes the archive and SHA256SUMS to .build/release/.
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
sed "s/^SWAN_CLI_VERSION=.*/SWAN_CLI_VERSION=$version/" cli/swan >"$stage/swan"
chmod 755 "$stage/swan"

# Sorted names, owner 0 and fixed mtimes, so the same commit gives the same archive.
tar --sort=name --owner=0 --group=0 --numeric-owner --mtime='@0' \
	-C "$stage" -czf "$out/$name" swan share
rm -rf "$stage"
(cd "$out" && sha256sum "$name" >SHA256SUMS)
echo "packaged $out/$name"
