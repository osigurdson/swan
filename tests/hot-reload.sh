#!/bin/sh
# Test the loader, fresh state and ordinary main without Wayland.
set -eu
root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT HUP INT TERM
cd "$dir"
cat > module.c <<'EOF'
#include "swan.h"
#include <stdio.h>
#include <assert.h>
static _Thread_local int *local;
static bool tick(void *p)
{
	assert(p == local);
	return false;
}
static void draw(struct swan_ui *ui, void *p)
{
	(void)ui;
	assert(p == local);
	printf("%d:%d\n", LABEL, ++*(int *)p);
}
#ifdef SWAN_HOT_ARGS
#include <string.h>
#include <getopt.h>
int main(int argc, char **argv)
{
	assert(argc == 4 && !argv[argc]);
	assert(!strcmp(argv[0], "demo"));
	assert(getopt(argc, argv, "n:") == 'n');
	assert(!strcmp(optarg, "two words"));
	assert(!strcmp(argv[3], ""));
	optarg[0] = 'X';
#else
int main(void)
{
#endif
	int state = 10;
	local = &state;
	FILE *file = tmpfile();
	assert(file);
	int status = swan_run(&(struct swan_app){
		.name = "hot-test", .poll = tick, .poll_ms = LABEL == 2 ? 10 : 100,
		.draw = draw, .state = &state
	});
	assert(!fclose(file));
	printf("cleanup %d\n", LABEL);
	return status;
}
EOF
cat > stub.c <<'EOF'
#define SWAN_BACKDROP
#include "swan.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int lines, backdrops;
void swan_backdrop(struct swan_ui *ui, void (*draw)(struct swan_ui *, void *), void *state)
{
	backdrops++;
	draw(ui, state);
}
struct swan_rect swan_window_rect(struct swan_ui *ui)
{
	(void)ui;
	return (struct swan_rect){0, 0, 320, 120};
}
int swan_text_height(struct swan_ui *ui) { (void)ui; return 16; }
int swan_text_width(struct swan_ui *ui, const char *s)
{
	(void)ui;
	return (int)strlen(s) * 8;
}
uint32_t swan_color(struct swan_ui *ui, enum swan_color role)
{
	(void)ui;
	return role;
}
void swan_fill(struct swan_ui *ui, struct swan_rect r, int radius, uint32_t color)
{
	(void)ui; (void)r; (void)radius;
	assert(color == SWAN_ERROR || color == SWAN_BASE_200 || color >> 24);
}
void swan_text(struct swan_ui *ui, int x, int y, const char *s, uint32_t color)
{
	(void)ui; (void)x; (void)y;
	assert(color == (lines ? SWAN_BASE_CONTENT : SWAN_ERROR));
	assert(!strcmp(s, lines ? "missing semicolon" : "demo.c:4"));
	lines++;
}

static void publish(const char *name)
{
	FILE *f = fopen("current.new", "w");
	assert(f);
	if (*name == '!')
		fprintf(f, "%s\n", name);
	else
		fprintf(f, "%s/%s\n", getenv("HOT_TEST_DIR"), name);
	assert(!fclose(f));
	assert(!rename("current.new", "current"));
}

int swan_run(const struct swan_app *app)
{
	app->draw(NULL, app->state);
	assert(app->poll_ms == 25);
	publish("!demo.c:4: error: missing semicolon");
	assert(app->poll(app->state));
	app->draw(NULL, app->state);
	assert(lines == 2 && backdrops == 1);
	publish("2.so");
	assert(app->poll(app->state));
	app->draw(NULL, app->state);
	assert(lines == 2 && backdrops == 1);
	assert(app->poll_ms == 10);
	publish("missing.so");
	assert(!app->poll(app->state));
	app->draw(NULL, app->state);
	return 0;
}
EOF
printf '1:11\n1:12\ncleanup 1\n2:11\n2:12\ncleanup 2\n' >expected
for arg_flag in '' -DSWAN_HOT_ARGS; do
	for label in 1 2; do
		${CC:-cc} -std=c11 -Wall -Wextra -Wpedantic -Werror -I"$root/include" \
			${arg_flag:+"$arg_flag"} -fPIC -shared -Dswan_run=swan_hot_run -DLABEL=$label \
			module.c -o "$label.so"
	done
	${CC:-cc} -std=c11 -Wall -Wextra -Wpedantic -Werror -I"$root/include" \
		${arg_flag:+"$arg_flag"} "$root/cli/templates/hot-host.c" stub.c -rdynamic -pthread -ldl -o host
	printf '%s/1.so\n' "$dir" >current
	HOT_TEST_DIR="$dir" ./host "$dir/current" demo -n "two words" "" > actual
	diff -u expected actual
done


cat > release.c <<'EOF'
#include "swan.h"
#include <assert.h>
int swan_run(const struct swan_app *app)
{
	assert(app->state);
	app->draw(NULL, app->state);
	return 0;
}
EOF
${CC:-cc} -std=c11 -Wall -Wextra -Wpedantic -Werror -I"$root/include" \
	-DLABEL=1 module.c release.c -o release
./release >actual
printf '1:11\ncleanup 1\n' >expected
diff -u expected actual
echo 'hot reload: fresh state, module cleanup, failed load recovery and normal main work'
