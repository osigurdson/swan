#!/bin/sh
# Shaders that an app can do without, where slangc is missing. Needs no GPU.
set -eu
root=$PWD
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
export HOME="$dir/home" CFLAGS="-Werror -Wpedantic"
unset SWAN_THEME SWAN_SHOT_SCALE
mkdir -p "$HOME" "$dir/bin" "$dir/app"
# Everything on PATH but slangc. The first of a name wins, as on PATH.
(
	IFS=:
	for folder in $PATH; do
		case $folder in /*) ;; *) continue ;; esac
		find "$folder/" -maxdepth 1 ! -type d ! -name slangc -exec ln -s -t "$dir/bin" {} + 2>/dev/null || true
	done
)
export PATH="$dir/bin"
cd "$dir/app"
echo "$root" >.swan-local
cat >app.c <<'EOF'
/* swan-shaders: optional */
#include "swan.h"
struct point {
    float x, y;
};
SW_SHADER(plain, float4 main(SwanFragment f) { return float4(f.primary, 1); });
SW_SHADER(moved, float4 main(SwanFragment f, point p) { return float4(p.x, p.y, 0, 1); });
SW_SHADER(unused, float4 main(SwanFragment f) { return float4(f.primary, 1); });
SW_SHADER_FILE(filed, "missing.slang");
SW_SHADER_PARTICLES(dots, 2, struct Particle { float2 at; };);
static void draw(sw_ui *ui, void *state) {
    (void)state;
    struct point p = { 1, 0 };
    sw_div(ui, sw_s.w_px(400)) {
        sw_shader(ui, plain);
        sw_shader(ui, moved, &p, sw_s.h_px(20), sw_s.bg.primary);
        sw_shader_at(ui, filed, 2, sw_s.w_px(30), sw_s.h_px(20));
        sw_shader_particles(ui, dots, 1, &p, sw_s.h_px(10));
    }
}
int main(void) {
    return sw_run(&(sw_app){ .draw = draw });
}
EOF
for mode in "" --debug; do
	"$root/cli/swan" build $mode app >log 2>&1 || { cat log; exit 1; }
	grep -q 'left out the shaders: slangc is missing' log || { cat log; exit 1; }
	# They take up the same space.
	SWAN_DEBUG=layout SWAN_SHOT=app.png ./app 2>&1 | sed -n 's/.*custom at .* size //p' >sizes
	printf '%s\n' '400 x 150' '400 x 20' '30 x 20' '400 x 10' | diff - sizes
done
# Other apps need them.
cp "$root/showcase/glow.c" .
if "$root/cli/swan" build glow >log 2>&1; then echo 'built without slangc'; exit 1; fi
grep -q 'need slangc' log
echo 'cli-optional-shaders: ok'
