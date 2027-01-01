#!/bin/sh
# Packages this checkout as a release for one kind of processor, that of the compiler:
# swan-VERSION-linux-ARCH.tar.gz in .build/release/, with the swan command and what
# `make install` would put in share/swan/VERSION: the compiled library, the headers, the
# templates, the examples and the sources to read. Beside it swan-VERSION-amalgamation.tar.gz,
# which is the same everywhere: swan.c and its headers, to add to a project by hand.
# Writes SHA256SUMS for both, which the release workflow makes again for all together.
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
single=swan-$version-amalgamation
rm -rf "$out"
mkdir -p "$stage/share/swan/$version" "$stage/$single"

make --no-print-directory release-dist
cp -R .build/release-dist/. "$stage/share/swan/$version/"
sh cli/build.sh "$stage/swan" "$version" -static
chmod 755 "$stage/swan"

for file in swan.c swan.h swan-icons.h; do
	install -m644 ".build/release-dist/$file" "$stage/$single/"
done

# Sorted names, owner 0 and fixed mtimes, so the same commit gives the same archive.
archive() { # FILE CONTENTS...
	file=$1
	shift
	tar --sort=name --owner=0 --group=0 --numeric-owner --mtime='@0' \
		-C "$stage" -czf "$out/$file" "$@"
}
archive "$name" swan share
archive "$single.tar.gz" "$single"
rm -rf "$stage"
(cd "$out" && sha256sum "$name" "$single.tar.gz" >SHA256SUMS)
echo "packaged $out/$name and $single.tar.gz"
