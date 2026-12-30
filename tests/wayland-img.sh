#!/bin/sh
# Optional live test of sw_img: an app that draws 60 times a second goes on
# doing so while a large JPEG is read, shows it, and gives the memory back.
# Then the file changes. Requires sway and grim.
set -eu
root=$PWD
dir=$(mktemp -d)
cleanup() {
	if [ -n "${app:-}" ]; then kill "$app" 2>/dev/null || :; fi
	if [ -n "${server:-}" ]; then kill "$server" 2>/dev/null || :; fi
	rm -rf "$dir"
}
trap cleanup EXIT
cd "$dir"
echo "$root" >.swan-local
unset SWAN_SHOT SWAN_SHOT_SCALE SWAN_THEME
cat >make.c <<'END'
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
/* make FILE WIDTH HEIGHT RED: blue with some red, and enough going on in it to
 * keep a decoder busy. */
int main(int argc, char **argv) {
    int w = argc > 4 ? atoi(argv[2]) : 0, h = argc > 4 ? atoi(argv[3]) : 0;
    unsigned char *p = malloc((size_t)w * h * 3), *at = p;
    unsigned noise = 1;
    for (long i = 0; i < (long)w * h; i++) {
        noise = noise * 1103515245 + 12345;
        *at++ = (unsigned char)atoi(argv[4]);
        *at++ = noise >> 16 & 63;
        *at++ = 200;
    }
    return !stbi_write_jpg(argv[1], w, h, 3, p, 85);
}
END
cc -O2 -w -I"$root/third_party/stb" -o make make.c -lm
./make big.jpg 8000 6000 40
cat >album.c <<'END'
#define _POSIX_C_SOURCE 200809L
#include "swan.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
struct album {
    int ticks;
    double last, worst, from;
};
static double ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}
static void memory(const char *when) {
    char line[256];
    FILE *f = fopen("/proc/self/status", "r");
    long now = 0, peak = 0;
    while (f && fgets(line, sizeof line, f)) {
        sscanf(line, "VmRSS: %ld", &now);
        sscanf(line, "VmHWM: %ld", &peak);
    }
    if (f)
        fclose(f);
    printf("memory %s: %.1f MB, at most %.1f MB\n", when, now / 1e3, peak / 1e3);
}
static bool tick(sw_io *io, void *data) {
    struct album *a = data;
    (void)io;
    a->ticks++;
    if (a->ticks == 60)
        memory("before");
    if (a->ticks == 240) {
        printf("longest wait between frames: %.1f ms\n", a->worst);
        memory("after");
    }
    fflush(stdout);
    return true;
}
static bool changed(sw_io *io, void *data) {
    (void)io;
    (void)data;
    return true;
}
static void start(sw_io *io, void *data) {
    (void)data;
    sw_io_every(io, 16, tick);
    sw_io_watch(io, "big.jpg", changed);
}
static void draw(sw_ui *ui, void *data) {
    struct album *a = data;
    double now = ms();
    if (a->ticks > 60 && now - a->last > a->worst)
        a->worst = now - a->last;
    a->last = now;
    char text[16];
    snprintf(text, sizeof text, "%d", a->ticks);
    sw_label(ui, text);
    if (a->ticks >= 60)
        sw_img(ui, "big.jpg", sw_s.w_full);
}
int main(void) {
    static struct album album;
    return sw_run(&(sw_app){ .name = "album",
                             .width = 400,
                             .height = 340,
                             .state = &album,
                             .draw = draw,
                             .start = start,
                             .max_fps = 60 });
}
END
"$root/cli/swan" build album
unset DISPLAY WAYLAND_DISPLAY SWAYSOCK
export HOME="$dir" XDG_STATE_HOME="$dir/state" # not the desktop's theme
export XDG_RUNTIME_DIR="$dir" WLR_BACKENDS=headless WLR_RENDERER=pixman
export WLR_LIBINPUT_NO_DEVICES=1
printf '%s\n' 'default_border none' 'output * mode 400x340@60Hz' >config
sway -c "$dir/config" >sway.log 2>&1 &
server=$!
for i in $(seq 1 100); do
	set -- "$dir"/wayland-[0-9]*
	[ ! -S "$1" ] || break
	sleep .05
done
export WAYLAND_DISPLAY=${1##*/}
[ -S "$dir/$WAYLAND_DISPLAY" ] || { cat sway.log; exit 1; }
SWAN_DEBUG=1 ./album >out 2>err &
app=$!
# Wait for a line that starts with $1 in file $2, $3 of them.
await() {
	for i in $(seq 1 200); do
		[ "$(grep -c "$1" "$2")" -lt "$3" ] || return 0
		sleep .05
	done
	echo "wayland-img: no \"$1\" in $2"
	cat out err sway.log
	exit 1
}
# The red of the pixel in the middle of the window.
red() {
	grim -g '200,200 1x1' -t ppm shot.ppm
	tail -c 3 shot.ppm | od -An -tu1 | awk '{ print $1 }'
}
await 'memory after' out 1
await 'sw_img: big.jpg' err 1
cat out
grep sw_img err
took=$(sed -n 's/.*took \([0-9]*\).*/\1/p' err | head -1)
worst=$(sed -n 's/longest.*: \([0-9]*\).*/\1/p' out)
if [ "$took" -lt 100 ] || [ "$worst" -ge 60 ]; then
	echo "wayland-img: a frame waited $worst ms, of the $took the picture took"
	exit 1
fi
[ "$(red)" -lt 70 ] || { echo "wayland-img: the picture isn't there"; exit 1; }
./make new.jpg 400 300 220
mv new.jpg big.jpg
await 'sw_img: big.jpg: 400' err 1
sleep .2
[ "$(red)" -gt 190 ] || { echo "wayland-img: the changed picture isn't there"; exit 1; }
echo 'wayland-img: ok'
