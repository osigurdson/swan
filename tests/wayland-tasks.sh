#!/bin/sh
# Optional live test of tasks in real windows: a debounced field that wakes an
# idle window, a task that reads a pipe, and a reload while one is reading.
# Requires sway.
set -eu
root=$PWD
dir=$(mktemp -d)
pids=
cleanup() {
	# shellcheck disable=SC2086
	[ -z "$pids" ] || kill $pids 2>/dev/null || :
	sleep .2
	rm -rf "$dir"
}
trap cleanup EXIT
export HOME="$dir/home" XDG_DATA_HOME="$dir/home/.local/share" XDG_CACHE_HOME="$dir/cache"
unset SWAN_SHOT SWAN_THEME SWAN_PREFS_FILE XDG_CONFIG_HOME XDG_STATE_HOME DISPLAY WAYLAND_DISPLAY SWAYSOCK
export XDG_RUNTIME_DIR="$dir" WLR_BACKENDS=headless WLR_RENDERER=pixman
export WLR_LIBINPUT_NO_DEVICES=1
mkdir -p "$HOME" "$dir/proj"
cd "$dir/proj"
echo "$root" >.swan-local
cat >work.c <<'END'
#define _GNU_SOURCE
#include "swan.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
struct reader {
    int fds[2], left, bytes;
    char buf[8];
};
struct panel {
    int frames;
    char text[16];
    long typed;
    bool settled;
};
static long now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
static void closed(void *data) {
    struct reader *r = data;
    close(r->fds[0]);
    close(r->fds[1]);
    fprintf(stderr, "version 1 closed\n");
}
static bool got(sw_io *io, void *data, ptrdiff_t n) {
    struct reader *r = data;
    int count = (int)n;
    sw_task_notify(io, &count);
    r->left -= count;
    if (r->left <= 0 && !getenv("STAY"))
        sw_task_done(io);
    else if (!sw_io_read(io, r->fds[0], r->buf, sizeof r->buf, got))
        sw_task_fail(io, "read");
    return false;
}
static bool more(sw_io *io, void *data) {
    struct reader *r = data;
    (void)io;
    if (write(r->fds[1], "swan", 4) != 4)
        abort();
    return false;
}
static void spin(sw_work *work, void *data) {
    (void)data;
    while (!sw_work_cancelled(work)) {
    }
    usleep(50000); /* the old code has to stay until this returns */
    fprintf(stderr, "version 1 stopped\n");
}
static bool spun(sw_io *io, void *state, void *data) {
    (void)io;
    (void)state;
    (void)data;
    abort();
}
static void updated(void *state, const void *event) {
    ((struct reader *)state)->bytes += *(const int *)event;
}
static void start(sw_io *io, void *state, void *data) {
    struct reader *r = state;
    (void)data;
    sw_task_on_notify(io, updated);
    r->left = 12;
    if (pipe2(r->fds, O_CLOEXEC) < 0)
        abort();
    sw_io_cleanup(io, closed);
    if (!sw_io_read(io, r->fds[0], r->buf, sizeof r->buf, got) ||
        !sw_io_after(io, 20, more) || !sw_io_after(io, 40, more) ||
        !sw_io_after(io, 60, more))
        abort();
    if (getenv("STAY") && !sw_io_work(io, spin, r, spun))
        abort();
}
static void draw(sw_ui *ui, void *data) {
    (void)data;
    struct panel *p = sw_state(ui, struct panel);
    sw_task *task = sw_task(ui, struct reader);
    const struct reader *r = task->state;
    if (task->status == SW_TASK_IDLE || (getenv("STAY") && task->status == SW_TASK_CANCELLED)) {
        sw_task_run(task, start, NULL);
        fprintf(stderr, "version 1 started\n");
    }
    if (getenv("STAY")) {
        if (r->bytes >= 12 && !p->settled) {
            p->settled = true;
            fprintf(stderr, "version 1 read %d\n", r->bytes);
        }
        return;
    }
    /* Then nothing moves but the field, once, and later its deadline. That
     * counts from the start of a frame, so it can look a little early here. */
    if (sw_input(ui, p->text, sizeof p->text, sw_s.debounce(300))) {
        fprintf(stderr, "settled %s after %ld ms, %d frames\n", p->text,
                (now() - p->typed + 50) / 100 * 100, p->frames);
        exit(0);
    }
    p->frames++;
    if (task->status == SW_TASK_DONE && !p->typed) {
        fprintf(stderr, "done %d\n", r->bytes);
        p->typed = now();
        p->frames = 0;
        sw_input_insert(ui, "x");
    }
}
int main(void) {
    return sw_run(&(sw_app){ .width = 200, .height = 100, .draw = draw });
}
END
echo 'output * mode 900x300' >"$dir/config"
sway -c "$dir/config" >"$dir/sway.log" 2>&1 &
pids=$!
for i in $(seq 1 100); do
	set -- "$dir"/wayland-[0-9]*
	[ ! -S "$1" ] || break
	sleep .05
done
export WAYLAND_DISPLAY=${1##*/}
[ -S "$dir/$WAYLAND_DISPLAY" ] || { cat "$dir/sway.log"; exit 1; }

fail() {
	echo "wayland-tasks: $1" >&2
	cat log >&2
	exit 1
}
swan=$root/cli/swan
timeout 40 "$swan" run work >log 2>&1 || fail 'run failed'
grep -q '^done 12$' log || fail 'the task did not read it all'
grep -Eq '^settled x after (300|400) ms, [1-9] frames$' log || fail 'the field did not settle by itself'

# The old code's run ends, with its read still waiting, before the new one's.
STAY=1 "$swan" run work --watch >log 2>&1 &
watch=$!
pids="$watch $pids"
waits() {
	for i in $(seq 1 600); do
		! grep -q "$1" log || return 0
		sleep .05
	done
	fail "no $1"
}
waits 'version 1 read 12'
sed 's/version 1/version 2/' work.c >new && mv new work.c
waits 'version 1 stopped'
waits 'version 1 closed'
waits 'version 2 started'
[ "$(grep -c 'version 1 closed' log)" = 1 ] || fail 'closed twice'
kill "$watch"
wait "$watch" 2>/dev/null || :
! grep -q 'AddressSanitizer\|runtime error' log || fail 'sanitizer'
echo 'wayland-tasks: ok'
