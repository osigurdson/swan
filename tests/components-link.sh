#!/bin/bash
# An app gets only the components it calls, and nothing for pictures unless it
# calls sw_img. For make check:
#   components-link.sh DIR LIBS OBJECT... -- COMPONENT-OBJECT...
# Links each public function of the components into an app that does nothing
# else, with each OBJECT, and looks at which of them are in the result.
set -eu -o pipefail

export DIR=$1 LIBS=$2 OBJECTS=
shift 2
while [ "$1" != -- ]; do
	OBJECTS="$OBJECTS $1"
	shift
done
shift
mkdir -p "$DIR"
${NM:-nm} -g --defined-only "$@" | awk 'NF == 3 { print $3 }' | sort -u >"$DIR/all"
[ -s "$DIR/all" ]

try() {
	fn=$1
	case $fn in
	sw_run) expected= ;;
	sw_btn_with) expected="sw_btn_at sw_btn_with" ;;
	sw_stepper_at) expected="sw_btn_at sw_stepper_at" ;; # it is made of buttons
	*) expected=$fn ;;
	esac
	n=0
	for object in $OBJECTS; do
		n=$((n + 1))
		# shellcheck disable=SC2086
		printf '%s\n' '#include "swan.h"' \
			'static void draw(sw_ui *ui, void *state) { (void)ui; (void)state; }' \
			"void (*volatile keep)(void) = (void (*)(void))$fn;" \
			'int main(void) { return !keep || sw_run(&(sw_app){ .draw = draw }); }' |
			${CC:-cc} -std=c11 -Iinclude -x c - -x none "$object" $LIBS -lm -Wl,--gc-sections -o "$DIR/$fn-$n"
		found=$(${NM:-nm} --defined-only "$DIR/$fn-$n" | awk '{ print $3 }' | { grep -Fxf "$DIR/all" || true; } |
			LC_ALL=C sort | paste -sd ' ' -)
		if [ "$found" != "$expected" ]; then
			echo "check: with only $fn, $object links [$found], expected [$expected]"
			exit 1
		fi
		# What reads, keeps and paints pictures, by the names of its functions.
		pictures=$(${NM:-nm} --defined-only "$DIR/$fn-$n" | awk '{ print $3 }' |
			{ grep -E '^(img_|picture_|svg_|stbi|sw__svg_|sw__picture_|sw__(add|size|place)_image|sw__(canvas_image|image_is)|canvas_stretch)' || true; } |
			LC_ALL=C sort | paste -sd ' ' -)
		if [ "$fn" = sw_img_with ]; then
			# If these change, or the compiler inlines them, change them above too.
			for name in img_thread picture_get svg_colors stbi__zbuild_huffman stbi__process_marker; do
				case $pictures in *$name*) ;; *)
					echo "check: with sw_img, $object lacks $name; it links [$pictures]"
					exit 1 ;;
				esac
			done
		elif [ -n "$pictures" ]; then
			echo "check: with only $fn, $object links [$pictures], which is for sw_img"
			exit 1
		fi
		rm "$DIR/$fn-$n"
	done
}
export -f try
{ echo sw_run && cat "$DIR/all"; } | xargs -P "$(nproc)" -I{} bash -euc 'try {}'
echo "check: an app gets only the components it calls ($(wc -l <"$DIR/all") functions, in both builds), and only sw_img links what reads pictures"
