#!/bin/sh
# swan agent inspect and check, and runs that end before they are done.
set -eu
repo=$PWD
swan=$repo/cli/swan
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
export HOME="$dir/home" XDG_CACHE_HOME="$dir/cache"
unset SWAN_SHOT_SCALE SWAN_SHOT_TICKS SWAN_SHOT_TIME SWAN_SHOT_SIZE SWAN_SHOT_INPUT SWAN_THEME \
	XDG_CONFIG_HOME XDG_STATE_HOME ASAN_OPTIONS
mkdir "$HOME" "$dir/proj"
cd "$dir/proj"
printf '%s\n' "$repo" >.swan-local
cp "$repo/examples/search.c" .

fails() { # TEXT ARGS...: it fails, and says so
	text=$1
	shift
	if "$swan" agent "$@" >out 2>&1; then
		echo "cli-agent: swan agent $* should fail"
		exit 1
	fi
	grep -qF -- "$text" out || { echo "cli-agent: swan agent $* doesn't say: $text"; cat out; exit 1; }
}

# The button and the label have the same text. Quiet if all is well.
"$swan" agent check search --type cal --expect button:Calgary --absent button:Banff \
	--key enter --expect label:Calgary --click button:Calgary --expect-enabled Clear >out 2>&1 || { cat out; exit 1; }
[ ! -s out ]
sed 's/enter && !found/enter \&\& found > 9/' search.c >broken.c
fails 'step 3, --expect label:Calgary: button "Calgary" is the only one, at ' \
	check broken --type cal --key enter --expect label:Calgary
fails 'step 1, --absent Jasper: button "Jasper" is at ' check search --absent Jasper
fails 'past the bottom of the window' check search --size 360x200
fails 'needs a value' check search --expect
fails 'is for swan agent check' inspect search --expect Banff

cat >all.c <<'C'
#include "swan.h"
#include <stdio.h>
#include <stdlib.h>
static bool on = true, tick, open;
static int level = 30, tab = 1, size, guests = 2;
static float x = 0.5f, y = 0.25f;
static char name[16] = "a \"b\"", note[32] = "1\n2";
static void draw(sw_ui *ui, void *state) {
    static const char *const names[] = { "Day", "Week" };
    (void)state;
    printf("from the app\n");
    sw_label(ui, "12:34");
    sw_input(ui, name, sizeof name);
    sw_textarea(ui, note, sizeof note);
    sw_toggle(ui, "Wifi", &on);
    sw_checkbox(ui, "", &tick, sw_s.title("Tick"));
    sw_radio(ui, "Big", &size, 1);
    sw_range(ui, &level);
    sw_tabs(ui, names, 2, &tab);
    sw_collapse(ui, "More", &open);
    sw_stepper(ui, &guests, 1, 8, 1);
    sw_pad(ui, &x, &y);
    sw_btn(ui, "Save", sw_s.disabled(true));
    sw_label(ui, "Hidden", sw_s.invisible(true));
    sw_div(ui, sw_s.overflow_y_auto, sw_s.h(5)) {
        sw_label(ui, "In");
        sw_label(ui, "Below");
    }
}
int main(void) { return sw_run(&(sw_app){ .width = 200, .height = 700, .draw = draw }); }
C
"$swan" agent inspect all >out 2>err || { cat err; exit 1; }
sed -E 's/ -?[0-9]+,-?[0-9]+ [0-9]+x[0-9]+( .*)?$/\1/' out >rows
diff - rows <<'E2'
label "12:34"
input "a \"b\"" all.c:13
textarea "1\n2" all.c:14
toggle "Wifi" on all.c:15
checkbox "Tick" off all.c:16
radio "Big" off all.c:17
range "30" all.c:18
tab "Day" off all.c:19
tab "Week" on all.c:19
collapse "More" closed all.c:20
button "-" all.c:21
stepper "2" all.c:21
button "+" all.c:21
pad "0.50, 0.25" all.c:22
button "Save" disabled all.c:23
label "In" all.c:25
label "Below" out-of-view all.c:25
E2
"$swan" agent check all --expect 12:34 --click toggle:Wifi --click + --expect stepper:3 --click Tick \
	--scale 2 --theme light 2>err || { cat err; exit 1; }
fails 'button "Save" is disabled, at ' check all --expect-enabled Save
fails 'button "Save" is disabled, at ' check all --click Save
fails 'label "Below" is out of view, at ' check all --expect Below
fails 'label "Below" is out of view, but at ' check all --absent Below
fails 'nothing says "Hidden"' check all --expect Hidden

# Values after an =, too, so that one can begin with -.
"$swan" agent check search --type=cal --expect=button:Calgary --absent=button:Banff --type "" >out 2>&1 || { cat out; exit 1; }
cat >timer.c <<'C'
#include "swan.h"
#include <stdio.h>
static int64_t ends;
static int left = 60;
static bool tick(sw_io *io, void *state) {
    (void)io, (void)state;
    if (ends) left = (int)((ends - sw_now_ms() + 999) / 1000);
    return ends != 0;
}
static void start(sw_io *io, void *state) { (void)state; sw_io_every(io, 100, tick); }
static void draw(sw_ui *ui, void *state) {
    char text[16];
    (void)state;
    snprintf(text, sizeof text, "%d left", left);
    sw_label(ui, text);
    if (sw_btn(ui, "Start")) ends = sw_now_ms() + 60000;
}
int main(void) { return sw_run(&(sw_app){ .width = 200, .height = 200, .start = start, .draw = draw }); }
C
"$swan" agent check timer --wait 5 --expect "60 left" --click Start --wait 3 --expect "57 left" --wait 57 \
	--expect "0 left" >out 2>&1 || { cat out; exit 1; }
fails "can't wait \"long\"" check timer --wait long
fails 'tasks can hold or run' check timer --tasks stop

# Every order: two clicks in one that breaks a rule, a crash after a timer, and nothing in a good one.
cat >orders.c <<'C'
#include "swan.h"
#include <stdlib.h>
static int coins = 1, unused;
static int64_t ends;
static bool late(sw_io *io, void *state) { (void)io, (void)state; if (sw_now_ms() > ends + 1000) abort(); return true; }
static sw_io *app_io;
static void start(sw_io *io, void *state) { (void)state; app_io = io; }
static const char *rules(const void *state) { (void)state; return coins < 0 ? "a debt" : NULL; }
static void draw(sw_ui *ui, void *state) {
    (void)state;
    if (sw_btn(ui, "Other")) unused++;
    if (sw_btn(ui, "Pay")) coins--;
    if (sw_btn(ui, "Wait")) { ends = sw_now_ms() + 500; sw_io_after(app_io, 500, late); }
}
int main(void) {
    return sw_run(&(sw_app){ .width = 200, .height = 200, .start = start, .rules = rules, .draw = draw });
}
C
fails "the app's rules: a debt" explore orders --for 2
grep -qF -- '--click button:Pay --click button:Pay' out
grep -qF 'the app crashed' out
grep -qF -- '--click button:Wait --sleep 3600.123' out
grep -qF '2 problems' out
fails "step 2, --click Pay: the app's rules: a debt" check orders --click Pay --click Pay
"$swan" agent explore orders --for 1 --skip Pay --skip Wait >out 2>&1 || { cat out; exit 1; }
grep -qF '0 problems' out
fails 'is for swan agent explore' check orders --skip Pay

# An app that ends too soon, or whose main says that all is well.
cat >quit.c <<'C'
#include "swan.h"
#include <stdlib.h>
static void draw(sw_ui *ui, void *state) {
    (void)state;
    if (sw_btn(ui, "Quit")) exit(0);
    if (sw_btn(ui, "Crash")) abort();
    if (sw_btn(ui, "Bug")) {
        char *volatile p = malloc(4);
        p[4] = 1;
        free(p);
    }
}
int main(void) {
    sw_run(&(sw_app){ .width = 200, .height = 200, .draw = draw });
    return 0;
}
C
echo 'int main(void) { return 0; }' >never.c
"$swan" agent shot quit 2>err
cp quit.png old.png
for tool in shot check inspect; do
	fails 'the app quit at step 1, --click Quit' $tool quit --click Quit
	fails 'nothing to click says "Nowhere"' $tool quit --click Nowhere
	fails 'the app crashed at step 2, --click Crash' $tool quit --hover Bug --click Crash
	fails 'the app quit at its start' $tool never
done
fails 'heap-buffer-overflow' check quit --click Bug
fails 'quit.png is from an earlier run' shot quit --click Quit
cmp quit.png old.png
# Nothing is left behind.
[ -z "$(find . -name '*.new')" ]
echo 'cli-agent: ok'
