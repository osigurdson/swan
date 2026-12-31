#!/bin/sh
# Help must work with no installed library and leave the project alone.
set -eu
swan=$PWD/cli/swan
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
cd "$dir"
export HOME="$dir" XDG_DATA_HOME="$dir/share" XDG_CACHE_HOME="$dir/cache"
printf '%s\n' missing-checkout >.swan-local

root=$("$swan")
for arg in help -h --help; do
	[ "$("$swan" "$arg")" = "$root" ]
done
for cmd in agent build doctor help init install path run version; do
	printf '%s\n' "$root" | grep -q "^  $cmd "
	page=$("$swan" help "$cmd")
	printf '%s\n' "$page" | grep -q "^  swan $cmd "
	[ "$("$swan" "$cmd" -h)" = "$page" ]
	[ "$("$swan" "$cmd" --help)" = "$page" ]
done
for tool in check docs inspect shot; do
	"$swan" agent | grep -q "^  $tool "
	page=$("$swan" help agent "$tool")
	printf '%s\n' "$page" | grep -q "^  swan agent $tool "
	[ "$("$swan" agent "$tool" --help)" = "$page" ]
done
if "$swan" shot bar >out 2>&1; then exit 1; fi
grep -q 'swan agent shot' out
if "$swan" agent nothing >out 2>&1; then exit 1; fi
[ "$("$swan" run bar --watch --help)" = "$("$swan" help run)" ]
for cmd in link unlink new; do
	if printf '%s\n' "$root" | grep -q "^  $cmd " || "$swan" "$cmd" --help >/dev/null 2>&1; then
		exit 1
	fi
done
if "$swan" init --help | grep -q -- '--link'; then
	exit 1
fi
if "$swan" init fresh --link "${swan%/cli/swan}" >out 2>&1; then
	exit 1
fi
grep -q 'unknown option --link' out
[ ! -e fresh ]
[ "$(cat .swan-local)" = missing-checkout ]
if "$swan" help missing >/dev/null 2>&1; then
	exit 1
fi
echo 'cli-help: ok'
