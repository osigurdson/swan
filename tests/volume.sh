#!/bin/sh
# Optional test of the volume functions against a real sound server: a private
# PipeWire, with an output that goes nowhere, in a sandbox that can't reach the
# sound card or the session. Requires pipewire, pipewire-pulse, wireplumber, pactl
# and bwrap.
set -eu
root=$PWD
if [ "${1:-}" != inside ]; then
	dir=$(mktemp -d)
	trap 'rm -rf "$dir"' EXIT
	cat >"$dir/volume.c" <<'END'
#include "swan-system.h"
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
/* Prints the volume whenever it changes, and does what it is told on stdin. */
int main(void) {
    char line[64];
    struct pollfd p[] = { { swansys_open_volume(), POLLIN, 0 },
                          { 0, POLLIN, 0 } };
    if (p[0].fd < 0)
        return 1;
    for (;;) {
        poll(p, 2, -1);
        if (p[0].revents) {
            uint64_t news;
            struct swansys_volume v;
            if (read(p[0].fd, &news, sizeof news) != sizeof news)
                return 2;
            if (swansys_read_volume(&v))
                printf("%d%s%s\n", v.percent, v.muted ? " muted" : "",
                       v.headphones ? " headphones" : "");
            else
                printf("none\n");
            fflush(stdout);
        }
        if (p[1].revents) {
            if (!fgets(line, sizeof line, stdin))
                return 0;
            if (!strncmp(line, "mute", 4))
                swansys_set_muted(atoi(line + 5));
            else
                swansys_set_volume(atoi(line));
        }
    }
}
END
	# shellcheck disable=SC2046
	${CC:-cc} -std=c11 -g -fsanitize=address,undefined -Iinclude -o "$dir/volume" "$dir/volume.c" src/system/volume.c
	# The system bus is in /run, and the session's in XDG_RUNTIME_DIR.
	env -i PATH="$PATH" HOME="$dir" XDG_RUNTIME_DIR="$dir" \
		bwrap --ro-bind / / --bind "$dir" "$dir" --tmpfs /run --dev /dev --proc /proc \
		--unshare-net --unshare-pid --unshare-ipc --die-with-parent \
		sh "$root/tests/volume.sh" inside
	exit
fi
cd "$HOME"
[ ! -e /dev/snd ]
serve() {
	pipewire >pipewire.log 2>&1 3>&- &
	pipewire=$!
	sleep .5
	wireplumber >wireplumber.log 2>&1 3>&- &
	manager=$!
	pipewire-pulse >pulse.log 2>&1 3>&- &
	pulse=$!
	for i in $(seq 1 100); do
		if pactl info >/dev/null 2>&1; then break; fi
		sleep .05
	done
	pactl load-module module-null-sink sink_name=laptop channels=2 >/dev/null
	# It takes the session manager a moment to be able to.
	for i in $(seq 1 100); do
		if pactl set-default-sink laptop 2>/dev/null; then return; fi
		sleep .05
	done
	echo 'volume: no session manager'
	cat wireplumber.log
	exit 1
}
expect() {
	for i in $(seq 1 120); do
		[ "$(tail -n 1 log)" != "$1" ] || return 0
		sleep .05
	done
	echo "volume: expected '$1', got:"
	cat log err pulse.log
	exit 1
}
mkfifo in
touch log
./volume <in >log 2>err &
app=$!
exec 3>in
sleep .5
# There is no sound server yet, and it is found when it comes.
[ ! -s log ]
serve
expect 100
pactl set-sink-volume laptop 40% 20%
expect 40
echo 80 >&3
expect 80
pactl get-sink-volume laptop | grep -q ' 80% .* 40% '
echo 'mute 1' >&3
expect '80 muted'
pactl get-sink-mute laptop | grep -q yes
pactl set-sink-mute laptop 0
expect 80
pactl load-module module-null-sink sink_name=my-headphones >/dev/null
pactl set-default-sink my-headphones
expect '100 headphones'
kill "$pulse" "$manager" "$pipewire"
expect none
serve
expect 100
exec 3>&-
wait "$app"
echo 'volume: ok'
