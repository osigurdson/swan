#!/bin/sh
# Installs the swan command and the compiled library from a GitHub release, for this kind
# of processor. No compiler needed to install, only to build apps.
#
#   curl -fsSL https://osigurdson.github.io/swan/install.sh | sh
#
# Environment:
#   SWAN_VERSION       a version to install, e.g. 0.1.0 (default: the latest release)
#   SWAN_RELEASE_BASE  where the release files are (default: GitHub's download URL)
#   SWAN_PREFIX        install under this prefix instead: bin/swan and share/swan/VERSION
#
# As a normal user it installs to ~/.local (no sudo); as root, to /usr/local.
set -eu

repo=osigurdson/swan
base=${SWAN_RELEASE_BASE:-https://github.com/$repo/releases/download}

say() { printf 'swan install: %s\n' "$*"; }
die() { printf 'swan install: %s\n' "$*" >&2; exit 1; }

[ "$(uname -s)" = Linux ] || die "swan runs on Linux only (Wayland)."
for tool in curl tar sha256sum; do
	command -v "$tool" >/dev/null 2>&1 || die "$tool is needed. Install it and run this again."
done

version=${SWAN_VERSION:-}
if [ -z "$version" ]; then
	# GitHub redirects /releases/latest to the newest tag, e.g. .../tag/v0.1.0.
	tag=$(curl -fsSLI -o /dev/null -w '%{url_effective}' "https://github.com/$repo/releases/latest") ||
		die "couldn't find the latest release. Set SWAN_VERSION to choose one."
	tag=${tag##*/}
	version=${tag#v}
fi
case $version in
	[0-9]*.[0-9]*.[0-9]*) ;;
	*) die "not a version: $version" ;;
esac

# There is an archive for each kind of processor. Releases up to 0.1.7 have one for all.
arch=$(uname -m)
archive=swan-$version-linux-$arch.tar.gz
old_archive=swan-$version-linux.tar.gz
tmp=$(mktemp -d) || die "couldn't make a temporary folder"
trap 'rm -rf "$tmp"' EXIT
cd "$tmp"

say "downloading swan $version"
curl -fsSL -o SHA256SUMS "$base/v$version/SHA256SUMS" ||
	die "couldn't download version $version from $base/v$version/"
if ! grep -q " $archive\$" SHA256SUMS; then
	grep -q " $old_archive\$" SHA256SUMS ||
		die "swan $version isn't compiled for $arch, only for x86_64 and aarch64. With a C compiler it
builds from source: clone https://github.com/$repo and run make install there."
	archive=$old_archive
fi
curl -fsSL -o "$archive" "$base/v$version/$archive" ||
	die "couldn't download $base/v$version/$archive"
# Checks the one archive we fetched against its line in SHA256SUMS.
grep " $archive\$" SHA256SUMS | sha256sum -c - >/dev/null || die "checksum mismatch; not installing"

mkdir unpacked
tar -xzf "$archive" -C unpacked
[ -f "unpacked/share/swan/$version/VERSION" ] || die "the archive doesn't hold swan $version"
command=unpacked/swan
# Releases 0.1.6 and 0.1.7 have a command for each processor in the one archive.
[ -f "$command" ] || command=unpacked/swan-$arch
[ -f "$command" ] || die "swan $version has no swan command for $arch"

if [ -n "${SWAN_PREFIX:-}" ]; then
	prefix=$SWAN_PREFIX
	datadir=$prefix/share
elif [ "$(id -u)" = 0 ]; then
	prefix=/usr/local
	datadir=$prefix/share
else
	prefix=$HOME/.local
	datadir=${XDG_DATA_HOME:-$HOME/.local/share}
fi
bindir=$prefix/bin
swan_data=$datadir/swan
cache=${XDG_CACHE_HOME:-$HOME/.cache}/swan

# One folder per series, as make install does: 0.1.x all live in share/swan/0.1, and 0.2.0 sits beside it.
series=${version%.*}

mkdir -p "$swan_data" "$bindir"
dest=$swan_data/$series
rm -rf "$dest.new"
cp -R "unpacked/share/swan/$version" "$dest.new"
for old in "$swan_data/$series" "$swan_data/$series".*; do
	case $old in *.new) continue ;; esac
	[ -d "$old" ] || continue
	[ "$old" = "$dest" ] || say "replacing swan ${old##*/}"
	rm -rf "$old"
done
mv "$dest.new" "$dest"
# Up to 0.1.7 the library was compiled here, into the cache.
rm -rf "$cache"/[0-9]*.[0-9]* "$cache"/watch/swan-*.o

cp "$command" "$bindir/swan.new"
chmod 755 "$bindir/swan.new"
mv "$bindir/swan.new" "$bindir/swan"

say "installed swan $version: $bindir/swan and $dest"
# Says so if the library doesn't fit this computer. Not for someone else's, and never a
# reason to fail.
if [ -z "${SWAN_PREFIX:-}" ]; then
	"$bindir/swan" _prepare "$dest" || true
fi
case ":$PATH:" in
	*":$bindir:"*) ;;
	*)
		say "warning: $bindir isn't on your PATH. Add it in your shell's config, e.g.:"
		printf '  export PATH="%s:$PATH"\n' "$bindir"
		;;
esac
say "run 'swan doctor' to check the build tools apps need"
