#!/bin/sh
# Packages this checkout as a release for one kind of processor, that of the compiler:
# swan-VERSION-linux-ARCH.tar.gz in .build/release/, with the swan command and what
# `make install` would put in share/swan/VERSION: the compiled library, the headers, the
# templates, the examples and the sources to read. Writes SHA256SUMS beside it, which the
# release workflow makes again for all of them together.
#
# The library fits systems with this one's glibc or a newer one, so releases are compiled
# in a container of Ubuntu 22.04: see .github/workflows/release.yml. The swan command is
# static, so it runs on any Linux, to say so where the library doesn't fit.
set -eu
cd "$(dirname "$0")/.."

# make package passes the version, from the newest tag or SWAN_VERSION.
version=${SWAN_VERSION:-}
[ -n "$version" ] || { echo "package-release: run it with make package" >&2; exit 1; }

arch=$(${CC:-cc} -dumpmachine)
arch=${arch%%-*}
out=.build/release
stage=$out/stage
name=swan-$version-linux-$arch.tar.gz
rm -rf "$out"
mkdir -p "$stage/share/swan/$version"

make --no-print-directory release-dist
cp -R .build/release-dist/. "$stage/share/swan/$version/"
sh cli/build.sh "$stage/swan" "$version" -static
chmod 755 "$stage/swan"

# Sorted names, owner 0 and fixed mtimes, so the same commit gives the same archive.
tar --sort=name --owner=0 --group=0 --numeric-owner --mtime='@0' \
	-C "$stage" -czf "$out/$name" swan share
rm -rf "$stage"
(cd "$out" && sha256sum "$name" >SHA256SUMS)
echo "packaged $out/$name"
