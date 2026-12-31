#!/bin/sh
# Optional live test. Start a private GPU-backed compositor, then compare two
# simultaneous child surfaces with the same app rendered by swan agent shot.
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
unset SWAN_SHOT SWAN_SHOT_SCALE SWAN_THEME SWAN_SHADER_PRESENT
cat >pair.c <<'END'
#include "swan.h"
SW_SHADER(tile,
    float4 main(SwanFragment f) { return float4(lerp(f.primary, f.theme.error, f.time), f.uv.x);
    }
);
struct fade {
    float mix;
};
SW_SHADER(faded,
    float4 main(SwanFragment f, fade d) { return float4(lerp(f.primary, f.theme.error, d.mix), f.uv.x);
    }
);
/* Stepped frame by frame here, but all at once for the reference. */
SW_SHADER_PARTICLES(sparks, 500,
    struct Particle { float2 at; float2 velocity; };
    Particle start(SwanStep s) {
        return { float2(random(s.index, 0), random(s.index, 1)) - 0.5,
             float2(random(s.index, 2), random(s.index, 3)) - 0.5 };
    }
    void step(inout Particle p, SwanStep s) {
        p.velocity -= 0.1 * p.at;
        p.at += 0.1 * p.velocity;
    }
    SwanSpot spot(Particle p) { return { p.at, 0.1, 0.5, 0.0 }; }
    float4 main(SwanFragment f, fade d) {
        return float4(lerp(f.theme.base100, f.primary, saturate(f.light)), 1);
    }
);
/* Ends on the reference frame only if changed data runs the shader again. */
static bool tick(sw_io *io, void *data) {
    (void)io;
    float *mix = data;
    if (*mix >= 1)
        return false;
    *mix += 0.25f;
    return true;
}
static void start(sw_io *io, void *data) {
    (void)data;
    sw_io_every(io, 50, tick);
}
static void draw(sw_ui *ui, void *data) {
    struct fade fade = { *(float *)data };
    sw_div(ui, sw_s.flex_row) {
        sw_shader_at(ui, tile, 0, sw_s.w(20), sw_s.h(16));
        sw_shader(ui, faded, &fade, sw_s.w(20), sw_s.h(16));
        sw_shader_particles(ui, sparks, (uint32_t)(fade.mix * 4), &fade,
                            sw_s.w(20), sw_s.h(16));
    }
}
int main(void) {
    float mix = 0;
    sw_app app = {
        .name = "pair", .draw = draw, .start = start, .state = &mix
    };
    return sw_run(&app);
}
END
"$root/cli/swan" build pair
export HOME="$dir" XDG_STATE_HOME="$dir/state" # not the desktop's theme
SWAN_SHOT_TICKS=4 SWAN_SHOT=reference.png ./pair
unset DISPLAY WAYLAND_DISPLAY SWAYSOCK
export XDG_RUNTIME_DIR="$dir" WLR_BACKENDS=headless WLR_RENDERER=gles2
export WLR_LIBINPUT_NO_DEVICES=1
echo 'default_border none' >config
sway -c "$dir/config" >sway.log 2>&1 &
server=$!
for i in $(seq 1 100); do
	set -- "$dir"/wayland-[0-9]*
	[ ! -S "$1" ] || break
	sleep .05
done
export WAYLAND_DISPLAY=${1##*/}
[ -S "$dir/$WAYLAND_DISPLAY" ] || { cat sway.log; exit 1; }
set -- "$dir"/sway-ipc.*.sock
[ -S "$1" ]
export SWAYSOCK="$1"
for mode in auto transfer canvas; do
	SWAN_DEBUG=1 SWAN_SHADER_PRESENT=$mode ./pair >log 2>&1 &
	app=$!
	# Give asynchronous configure, shader compilation and parent commit time.
	for i in $(seq 1 60); do
		kill -0 "$app" || { cat log; exit 1; }
		grim frame.png
		magick frame.png -crop 272x80+0+0 +repage live.png
		# Allow two levels of rounding in the compositor's alpha blend.
		if magick compare -metric AE -fuzz 1% reference.png live.png null: 2>/dev/null; then break; fi
		sleep .05
	done
	cat log
	magick compare -metric AE -fuzz 1% reference.png live.png null: 2>/dev/null
	case $mode in
	auto) test "$(grep -c 'Wayland swapchain' log)" -ge 3 ;;
	transfer) test "$(grep -c 'images, transfer' log)" -ge 2 ;;
	canvas) grep -q 'canvas fallback' log ;;
	esac
	swaymsg -q '[app_id="pair"] kill'
	wait "$app"
	app=''
done

# A shader with f.time moves without the app's draw, and step stops when it says
# so. Where the shader is copied to the window instead, that does need draw.
cat >motion.c <<'END'
#include "swan.h"
#include <stdio.h>
SW_SHADER(clock,
    float4 main(SwanFragment f) {
        return float4(lerp(f.theme.base100, f.primary, frac(f.time)), 1);
    }
);
SW_SHADER(still, float4 main(SwanFragment f) { return float4(f.primary, 1); });
static bool step(void *data) {
    int *steps = data;
    fprintf(stderr, "step %d\n", ++*steps);
    return *steps < 30;
}
static void draw(sw_ui *ui, void *data) {
    (void)data;
#ifdef STILL
    sw_shader(ui, still, sw_s.w(20), sw_s.h(16));
#else
    sw_shader(ui, clock, sw_s.w(20), sw_s.h(16));
#endif
}
int main(void) {
    int steps = 0;
    return sw_run(&(sw_app){
        .name = "motion", .draw = draw, .state = &steps, .step = step });
}
END
sed 's/^#include "swan.h"/#define STILL\n&/; s/(clock,/(clock_unused,/' motion.c >still.c
"$root/cli/swan" build motion
"$root/cli/swan" build still
# How many more lines after has than before.
more() { echo $(($(grep -c "$1" after || :) - $(grep -c "$1" before || :))); }
run() { # program, mode
	SWAN_DEBUG=1 SWAN_SHADER_PRESENT=$2 "./$1" >log 2>&1 &
	app=$!
	sleep 3
	cp log before
	grim -g '8,8 40x40' one.png
	sleep .45
	grim -g '8,8 40x40' two.png
	sleep .55
	cp log after
	swaymsg -q '[app_id="motion"] kill'
	wait "$app"
	app=''
	# Half a second of steps, and then no more.
	test "$(grep -c '^step' after)" = 30
	draws=$(more 'swan: frame')
	moves=$(more 'surfaces moved')
	echo "$1 $2: $draws draws and $moves moves in a second"
}
run motion auto
test "$draws" = 0
test "$moves" -ge 20
test "$moves" -le 40
if cmp -s one.png two.png; then echo 'the shader stood still'; exit 1; fi
run motion canvas
test "$draws" -ge 20
if cmp -s one.png two.png; then echo 'the shader stood still'; exit 1; fi
run still auto
test "$draws" = 0
test "$moves" = 0
