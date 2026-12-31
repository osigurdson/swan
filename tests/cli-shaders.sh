#!/bin/sh
# Optional end-to-end test. Requires slangc, Vulkan 1.1 and ImageMagick.
set -eu
root=$PWD
swan=$root/cli/swan
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
cd "$dir"
printf '%s\n' "$root" >.swan-local
unset SWAN_SHOT_SCALE SWAN_THEME
export CFLAGS="-Werror -Wpedantic"
cp "$root/showcase/glow.c" inline.c
"$swan" build inline
SWAN_SHOT=inline.png ./inline
# Compare the centre and edge, so a missing shader cannot pass by matching
# another blank frame.
test "$(magick inline.png -format '%[pixel:p{120,120}]' info:)" != \
     "$(magick inline.png -format '%[pixel:p{10,10}]' info:)"
sed -n '/float4 main/,/^[[:space:]]*}/p' inline.c >glow.slang
sed '/^SW_SHADER(/,/^);/c\
SW_SHADER_FILE(glow, "glow.slang");' inline.c >external.c
"$swan" build external
rm glow.slang
SWAN_SHOT=external.png ./external
cmp inline.png external.png
# Compare shader output to Swan canvas colours, including both legacy aliases,
# ramp origin and perceptual conversions. A plain sw_shader uses its own clock.
cat >roles.c <<'EOF'
#include "swan.h"
SW_SHADER(strip,
    float4 main(SwanFragment f) {
        float3 color = f.theme.glow(-1.0);
        if (f.uv.x > 0.2) color = fromOKLCH(toOKLCH(f.primary));
        if (f.uv.x > 0.4) color = mixOKLab(f.primary, f.accent, 1.0);
        if (f.uv.x > 0.6) color = f.theme.warningContent;
        if (f.uv.x > 0.8) color = f.theme.muted;
        return float4(color, 1);
    }
);
static void draw(sw_ui *ui, void *state) {
    (void)state;
    sw_shader(ui, strip, sw_s.w_px(100), sw_s.h_px(16));
    sw_color roles[] = { SW_BASE_100, SW_PRIMARY, SW_ACCENT, SW_WARNING_CONTENT,
                         SW_MUTED };
    sw_space(ui, 100, 16);
    for (int i = 0; i < 5; ++i)
        sw_fill(ui, (sw_rect){ 20 * i, 0, 20, 16 }, 0, roles[i]);
}
int main(void) {
    sw_app app = { .draw = draw };
    return sw_run(&app);
}
EOF
"$swan" build roles
for theme in $(sed -n 's/.*\.name = "\([^"]*\)".*/\1/p' "$root/src/core/themes.c"); do
    SWAN_THEME=$theme SWAN_SHOT=roles.png ./roles
    magick roles.png -crop 100x16+8+8 +repage rgb:shader.rgb
    magick roles.png -crop 100x16+8+32 +repage rgb:cpu.rgb
    cmp cpu.rgb shader.rgb
done
# App data: every field type and an array arrive intact, f.size is physical
# pixels, and a shader without a size of its own fills the space it is given.
cat >data.c <<'EOF'
#include "swan.h"
struct probe {
    float a, b[2]; // comments; are skipped
    int c;         /* so { are } these */
    unsigned d;
    uint32_t e[3];
};
SW_SHADER(data,
    float4 main(SwanFragment f, probe p) {
        bool ok = p.a == 0.5 && p.b[0] == -2.0 && p.b[1] == 3.0 && p.c == -7 &&
                  p.d == 4000000000u && p.e[0] == 1 && p.e[2] == 3 &&
                  f.size.x == 200.0 && f.size.y == 100.0 && f.time == 0.0;
        // The bands loop without a seam, and pass through the theme's hues.
        float3 a = f.theme.bands(1.0 / 6.0), hue = toOKLCH(f.primary);
        ok = ok && all(f.theme.bands(-0.75) == f.theme.bands(0.25)) &&
             distance(f.theme.bands(0.9999), f.theme.bands(0.0)) < 0.01 &&
             distance(a, f.theme.bands(0.0)) > 0.1 &&
             abs(toOKLCH(a).z - hue.z) < 0.05;
        return float4(ok ? f.theme.success : f.theme.error, 1);
    }
);
static void draw(sw_ui *ui, void *state) {
    (void)state;
    struct probe p = { 0.5f, { -2, 3 }, -7, 4000000000u, { 1, 2, 3 } };
    sw_div(ui, sw_s.flex_row, sw_s.w_px(100), sw_s.h_px(50)) {
        sw_shader(ui, data, &p, sw_s.grow(1));
    }
    sw_div(ui, sw_s.flex_row, sw_s.w_px(100), sw_s.h_px(50), sw_s.bg.success) {
    }
}
int main(void) {
    sw_app app = { .draw = draw };
    return sw_run(&app);
}
EOF
"$swan" build data
for theme in dark light; do
    SWAN_THEME=$theme SWAN_SHOT_SCALE=2 SWAN_SHOT=data.png ./data
    magick data.png -crop 200x100+16+16 +repage rgb:shader.rgb
    magick data.png -crop 200x100+16+132 +repage rgb:cpu.rgb
    cmp cpu.rgb shader.rgb
done
# Without a size it is 300 x 150 and stretches, but one that grows can be smaller.
cat >sizes.c <<'EOF'
#include "swan.h"
SW_SHADER(plain, float4 main(SwanFragment f) { return float4(f.primary, 1); });
static void draw(sw_ui *ui, void *state) {
    (void)state;
    sw_div(ui, sw_s.w_px(400)) {
        sw_shader(ui, plain);
    }
    sw_div(ui, sw_s.w_px(400), sw_s.items.start) {
        sw_shader(ui, plain);
    }
    sw_div(ui, sw_s.w_px(200), sw_s.flex_row) {
        sw_shader(ui, plain);
    }
    sw_div(ui, sw_s.h_px(40)) {
        sw_shader(ui, plain, sw_s.grow(1));
    }
}
int main(void) {
    return sw_run(&(sw_app){ .draw = draw });
}
EOF
"$swan" build sizes
SWAN_DEBUG=layout SWAN_SHOT=sizes.png ./sizes 2>&1 | sed -n 's/.*custom at .* size //p' >sizes.txt
printf '%s\n' '400 x 150' '300 x 150' '200 x 150' '400 x 40' | diff - sizes.txt
# The same with more than fits in push constants: 64 KB, the most there can be.
# A second drawing of the shader keeps its own.
sed 's/e\[3\];/e[3], more[16376];/
s/p.d == 4000000000u/& \&\& p.more[16375] == 9 \&\& p.more[8000] == 0/
s/{ 1, 2, 3 } }/{ 1, 2, 3 }, { 0 } }/
s/^    struct probe p = .*/&\
    p.more[16375] = 9;/
/^    sw_div.*sw_s.bg.success/,/^    }/s/^    }$/&\
    p.more[16375] = 8;\
    sw_shader(ui, data, \&p, sw_s.w_px(100), sw_s.h_px(50));/' data.c >large.c
"$swan" build large
SWAN_THEME=dark SWAN_SHOT_SCALE=2 SWAN_SHOT=large.png ./large
magick large.png -crop 200x100+16+16 +repage rgb:shader.rgb
magick large.png -crop 200x100+16+132 +repage rgb:cpu.rgb
cmp cpu.rgb shader.rgb
magick large.png -crop 200x100+16+248 +repage rgb:shader.rgb
if cmp -s cpu.rgb shader.rgb; then echo 'the drawings shared their data'; exit 1; fi
# Mistakes are explained, not drawn.
refuse() {
    if "$swan" build wrong >log 2>&1; then echo "built: $1"; exit 1; fi
    grep -F "$1" log
}
sed 's/float a,/double a,/' data.c >wrong.c
refuse "'double a, b[2]' can't be shader data"
sed 's/e\[3\];/e[20000];/' data.c >wrong.c
refuse 'struct probe is 80020 bytes'
sed 's/struct probe {/struct other {/' data.c >wrong.c
refuse 'define struct probe in this file'
sed 's/sw_shader(ui, data, &p,/sw_shader(ui, data,/; s/struct probe p = .*//' data.c >undrawn.c
"$swan" build undrawn
if SWAN_SHOT=no.png ./undrawn 2>log; then exit 1; fi
grep -F 'shader data takes a struct of 32 bytes, but was given 0' log
cat >unasked.c <<'EOF'
#include "swan.h"
struct probe {
    float a;
};
SW_SHADER(plain, float4 main(SwanFragment f) { return float4(f.primary, 1); });
static void draw(sw_ui *ui, void *state) {
    sw_shader(ui, plain, (struct probe *)state);
}
int main(void) {
    struct probe p = { 1 };
    return sw_run(&(sw_app){ .draw = draw, .state = &p });
}
EOF
"$swan" build unasked
if SWAN_SHOT=no.png ./unasked 2>log; then exit 1; fi
grep -F 'shader plain was given a struct, but its main takes none' log
# f.time is the app's clock, with a struct or without. sw_shader_at has its own.
cat >clock.c <<'EOF'
#include "swan.h"
struct when {
    float then;
};
SW_SHADER(alone, float4 main(SwanFragment f) {
    return float4(f.time == 2.5 ? f.theme.success : f.theme.error, 1); });
SW_SHADER(since, float4 main(SwanFragment f, when w) {
    return float4(f.time - w.then == 2.0 ? f.theme.success : f.theme.error, 1); });
static void draw(sw_ui *ui, void *state) {
    (void)state;
    struct when w = { sw_time(ui) - 2 }, other = { 5 };
    sw_div(ui, sw_s.gap(0)) {
        sw_shader(ui, alone, sw_s.h_px(10));
        sw_shader(ui, since, &w, sw_s.h_px(10));
        sw_shader_at(ui, since, 7, &other, sw_s.h_px(10));
        sw_shader_at(ui, alone, 2.5f, sw_s.h_px(10));
        sw_div(ui, sw_s.h_px(10), sw_s.bg.success) {
        }
    }
}
int main(void) {
    return sw_run(&(sw_app){ .width = 66, .height = 66, .draw = draw });
}
EOF
"$swan" build clock
SWAN_SHOT_TIME=2.5 SWAN_SHOT=clock.png ./clock
test "$(magick clock.png -crop 50x50+8+8 +repage -format %k info:)" = 1
sed 's/e\[3\];/e[MANY];/' data.c >wrong.c
refuse "MANY isn't a whole number that this file defines"
# A number the file defines is one for the shader as well, but swan's own code
# doesn't see it.
sed 's/^struct probe {/#define MANY 3 \/* of e *\/\n#define HALF 0.5f\n#define pixels 9\n&/
s/e\[3\];/e[MANY];/; s/bool ok = /bool ok = MANY == 3 \&\& HALF == 0.5 \&\& pixels == 9 \&\& /' data.c >defined.c
grep -q 'bool ok = MANY' defined.c
"$swan" build defined
SWAN_THEME=dark SWAN_SHOT_SCALE=2 SWAN_SHOT=defined.png ./defined
magick defined.png -crop 200x100+16+16 +repage rgb:shader.rgb
magick defined.png -crop 200x100+16+132 +repage rgb:cpu.rgb
cmp cpu.rgb shader.rgb
# Particles: two start apart and move right by an exact amount each step.
cat >dots.c <<'EOF'
#include "swan.h"
struct push {
    float by;
};
SW_SHADER_PARTICLES(dots, 2,
    struct Particle { float2 at; float mark; }; // 12 bytes, padded to 16
    Particle start(SwanStep s) {
        return { float2(-0.75, s.index == 0 ? -0.5 : 0.5), s.index };
    }
    void step(inout Particle p, SwanStep s, push w) {
        p.at.x += s.count == 2 && s.aspect == 1.0 && s.step < 100 ? w.by : 9.0;
    }
    SwanSpot spot(Particle p) { return { p.at, 0.2, 4.0, p.mark }; }
    float4 main(SwanFragment f) {
        if (f.light == 0.0) return float4(f.theme.base100, 1);
        return float4(f.tint > 0.5 ? f.theme.success : f.theme.error, 1);
    }
);
static bool tick(sw_io *io, void *state) {
    (void)io;
    ++*(uint32_t *)state;
    return true;
}
static void start(sw_io *io, void *data) {
    (void)data;
    sw_io_every(io, 10, tick);
}
static void draw(sw_ui *ui, void *state) {
    struct push push = { 0.25f };
    uint32_t steps = *(uint32_t *)state;
    sw_shader_particles(ui, dots, steps, &push, sw_s.w_px(80), sw_s.h_px(80));
    sw_fill(ui, (sw_rect){ 0, 100, 8, 8 }, 0, SW_ERROR);
    sw_fill(ui, (sw_rect){ 8, 100, 8, 8 }, 0, SW_SUCCESS);
    sw_fill(ui, (sw_rect){ 16, 100, 8, 8 }, 0, SW_BASE_100);
}
int main(void) {
    uint32_t steps = 0;
    sw_app app = { .width = 96,
                   .height = 130,
                   .draw = draw,
                   .start = start,
                   .state = &steps };
    return sw_run(&app);
}
EOF
"$swan" build dots
pixel() { magick dots.png -format "%[pixel:p{$1,$2}]" info:; }
for n in 1 4; do
    SWAN_SHOT_TICKS=$n SWAN_SHOT=dots.png ./dots
    x=$((8 + 10 + 10 * n)) # -0.75 is 10 px in, and a step is 10 px
    y=$(magick dots.png -format '%[fx:h]' info:)
    test "$y" = 130
    test "$(pixel $x 28)" = "$(pixel 4 104)"
    test "$(pixel $x 68)" = "$(pixel 12 104)"
    test "$(pixel $((x - 12)) 28)" = "$(pixel 20 104)"
done
cp dots.png again.png
SWAN_SHOT_TICKS=4 SWAN_SHOT=dots.png ./dots
cmp dots.png again.png
sed 's/void step(/void move(/' dots.c >wrong.c
refuse 'dots needs void step(inout Particle p, SwanStep s)'
sed 's/(dots, 2,/(dots, COUNT,/' dots.c >wrong.c
refuse 'needs a number of particles'
sed 's/w\.by/w.missing/' dots.c >wrong.c
refuse "wrong.c:$(grep -n w.missing wrong.c | cut -d: -f1):"
# Only shaders that changed are compiled again.
mkdir -p count parts
cat >count/slangc <<EOF
#!/bin/sh
echo run >>"$dir/count/runs"
exec "$(command -v slangc)" "\$@"
EOF
chmod +x count/slangc
compiled() { # compiled N: build two, with N shaders compiled
    : >count/runs
    PATH="$dir/count:$PATH" "$swan" build two >log 2>&1 || { cat log; exit 1; }
    test "$(wc -l <count/runs)" = "$1" || { echo "compiled $(wc -l <count/runs) shaders, not $1"; exit 1; }
    SWAN_SHOT=two.png ./two
}
printf 'public float3 paint() { return float3(1, 0, 0); }\n' >parts/paint.slang
cat >two.c <<'EOF'
#include "swan.h"
SW_SHADER(left,
    import parts.paint;
    float4 main(SwanFragment f) { return float4(paint(), 1); }
);
SW_SHADER(right,
    float4 main(SwanFragment f) { int odd = 1; return float4(0, 0, odd ? 1.0 : 0.5, 1); }
);
static void draw(sw_ui *ui, void *state) {
    (void)state;
    sw_shader(ui, left, sw_s.w_px(20), sw_s.h_px(20));
    sw_shader(ui, right, sw_s.w_px(20), sw_s.h_px(20));
}
int main(void) {
    return sw_run(&(sw_app){ .draw = draw });
}
EOF
color() { magick two.png -format "%[pixel:p{12,$1}]" info:; }
compiled 2
test "$(color 12)" = 'srgb(255,0,0)'
grep -q 'two.c:7' log
compiled 0
grep -q 'two.c:7' log
# Moved down a line: only the one with a warning, whose line number changed.
sed -i '1a\
' two.c
compiled 1
grep -q 'two.c:8' log
sed -i 's/float4(0, 0, odd/float4(0, 1, odd/' two.c
compiled 1
test "$(color 40)" = 'srgb(0,255,255)'
sed -i 's/float3(1, 0, 0)/float3(0, 1, 0)/' parts/paint.slang
compiled 1
test "$(color 12)" = 'srgb(0,255,0)'
# So is swan's own part, but only when it changes.
runtime=$(ls .build/shader-runtime-*.o)
built=$(stat -c %Y%i "$runtime")
compiled 0
test "$(stat -c %Y%i "$runtime")" = "$built"
grep -q shader-present.h "$runtime.key"
sed 's/f.theme.glow/f.missing/' inline.c >bad.c
if "$swan" build bad >log 2>&1; then exit 1; fi
line=$(grep -n f.missing bad.c | cut -d: -f1)
grep -F "bad.c:$line:" log
# Without a driver or the library, only the shader is missing.
: >count/libvulkan.so.1
VK_DRIVER_FILES=/nonexistent VK_ICD_FILENAMES=/nonexistent SWAN_SHOT=driver.png ./inline 2>log
test "$(grep -c 'shaders are left out: they need a driver' log)" = 1
LD_LIBRARY_PATH=$dir/count SWAN_SHOT=library.png ./inline 2>log
test "$(grep -c 'shaders are left out: there is no libvulkan' log)" = 1
cmp driver.png library.png
magick inline.png -crop 296x240+240+0 +repage rgb:shader.rgb
magick library.png -crop 296x240+240+0 +repage rgb:cpu.rgb
cmp cpu.rgb shader.rgb
test "$(magick library.png -crop 200x200+20+20 +repage -format %k info:)" = 1
cp "$root/examples/blink.c" cpu.c
echo '/* SW_SHADER(ignore, invalid) */' >>cpu.c
"$swan" build cpu
if grep -q libvulkan cpu; then exit 1; fi
