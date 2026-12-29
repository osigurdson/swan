#!/bin/sh
# Compiles the swan command: cli/build.sh OUT [VERSION] [FLAGS...], with CC. The one place
# that knows how: cli/swan, make install and tools/package-release.sh use it.
set -eu
out=$1
version=${2:-dev}
[ $# -lt 2 ] || shift
shift
cli=${0%/*}
uring=$cli/../third_party/liburing
tmp=$out.$$
trap 'rm -f "$tmp" "$tmp.time"' EXIT
: >"$tmp.time"
# make check compiles it with warnings.
# shellcheck disable=SC2086 # CC may be a command with arguments
${CC:-cc} -std=c11 -O2 -D_GNU_SOURCE -DSWAN_CLI_VERSION="\"$version\"" \
	-ffunction-sections -fdata-sections -Wl,--gc-sections -s "$@" \
	-I"$uring" -isystem "$uring/include" -o "$tmp" "$cli"/*.c \
	"$uring/setup.c" "$uring/queue.c" "$uring/register.c"
# As old as the start, so that what was saved meanwhile is newer.
touch -r "$tmp.time" "$tmp"
mv "$tmp" "$out"
