// The examples in the picker.
const EXAMPLES = [
	{
		name: "Settings card",
		note: "Page 1 of the field guide, rewritten with sw_div and the Tailwind-style names.",
		code: String.raw`#include "swan.h"

static void draw(struct swan_ui *ui, void *data)
{
    const sw_style card = SW_STYLE(sw_s.p(6), sw_s.rounded.lg);
    sw_div(ui, card, sw_s.gap(4), sw_s.bg.base_200) {
        sw_label(ui, "Settings", sw_s.font.bold, sw_s.text._2xl);
        sw_div(ui, sw_s.flex_row, sw_s.gap(2), sw_s.items.center) {
            if (sw_btn(ui, "Cancel", sw_s.ghost)) cancel();
            if (sw_btn(ui, "Save", sw_s.primary)) save_settings();
        }
    }
}
`,
	},
	{
		name: "Notifications",
		note: "Page 3 of the guide. With no draw function, the code is the body of draw. Drag the window wider.",
		code: String.raw`sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.gap(3), sw_s.p(4)) {
    sw_label(ui, "Notifications", sw_s.font.bold);
    sw_spacer(ui);
    sw_btn(ui, "Enable", sw_s.primary);
}
`,
	},
	{
		name: "Counter",
		note: "examples/counter.c in the new API: a whole program, with state.",
		code: String.raw`/* A fitted window with two buttons and a disabled state. */
#include "swan.h"
#include <stdio.h>

struct state {
    int count;
};

static void draw(sw_ui *ui, void *data)
{
    struct state *state = data;
    char text[32];
    snprintf(text, sizeof text, "Value: %d", state->count);
    sw_label(ui, text);
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        if (sw_btn(ui, "Up"))
            state->count++;
        if (sw_btn(ui, "Down", sw_s.disabled(state->count == 0)))
            state->count--;
    }
}

int main(void)
{
    struct state state = { .count = 0 };
    sw_app app = {
        .name = "counter",
        .draw = draw,
        .state = &state,
    };
    return sw_run(&app);
}
`,
	},
	{
		name: "Theme studio",
		note: "examples/swatches.c in the new API: loops, keys and theme switching.",
		code: String.raw`/* Preview theme colours and switch themes at runtime. */
#include "swan.h"

struct state {
    int start;
};

static void draw(sw_ui *ui, void *data)
{
    struct state *s = data;
    sw_label(ui, "Theme studio", sw_s.text._2xl, sw_s.font.bold);

    sw_div(ui, sw_s.flex_row) {
        sw_color roles[] = { sw_c.primary, sw_c.secondary, sw_c.accent,
                             sw_c.success, sw_c.warning,   sw_c.error };
        for (int i = 0; i < 6; i++)
            sw_fill(ui, sw_space(ui, 50, 28), 6, roles[i]);
    }
    for (int r = 0; r < 2; r++) {
        sw_div(ui, sw_s.flex_row) {
            for (int c = 0; c < 3; c++) {
                int id = s->start + 3 * r + c;
                const char *name = sw_theme_at(id);
                if (!name)
                    continue;
                sw_key(ui, id) {
                    if (sw_btn(ui, name, sw_s.flex_1, sw_s.sm, sw_s.outline))
                        sw_set_theme(ui, name);
                }
            }
        }
    }
    if (sw_btn(ui, "Next page", sw_s.ghost))
        s->start = sw_theme_at(s->start + 6) ? s->start + 6 : 0;
    sw_label(ui, sw_theme_name(ui), sw_s.text.center, sw_s.text.muted);
}

int main(void)
{
    struct state state = { 0 };
    sw_app app = {
        .name = "swatches",
        .theme = "catppuccin",
        .width = 360,
        .height = 214,
        .draw = draw,
        .state = &state,
    };
    return sw_run(&app);
}
`,
	},
	{
		name: "Task list",
		note: "Text input, a scrolling list, and keys that keep each row's identity.",
		code: String.raw`#include "swan.h"
#include <stdio.h>
#include <string.h>

#define MAX 32

struct task {
    int id;
    bool done;
    char text[48];
};

struct state {
    struct task tasks[MAX];
    int count, next_id;
    char draft[48];
};

static void add(struct state *s, const char *text)
{
    if (s->count == MAX || strlen(text) == 0)
        return;
    struct task *t = &s->tasks[s->count++];
    t->id = s->next_id++;
    t->done = false;
    snprintf(t->text, sizeof t->text, "%s", text);
}

static void task_row(sw_ui *ui, struct task *t)
{
    sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.px(3), sw_s.py(1.5),
           sw_s.rounded.md, sw_s.bg.base_200) {
        sw_label(ui, t->text,
                 t->done ? sw_s.text.muted : sw_s.text.base_content);
        sw_spacer(ui);
        if (sw_btn(ui, t->done ? "Undo" : "Done", sw_s.sm,
                   t->done ? sw_s.ghost : sw_s.outline))
            t->done = !t->done;
    }
}

static void draw(sw_ui *ui, void *data)
{
    struct state *s = data;
    sw_label(ui, "Tasks", sw_s.font.bold, sw_s.text.xl);
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_input(ui, s->draft, sizeof s->draft, sw_s.flex_1, sw_s.autofocus);
        bool entered = sw_input_submitted(ui);
        if (sw_btn(ui, "Add", sw_s.primary) || entered) {
            add(s, s->draft);
            s->draft[0] = 0;
        }
    }
    sw_div(ui, sw_s.flex_1, sw_s.gap(1), sw_s.overflow_y_auto) {
        for (int i = 0; i < s->count; i++) {
            sw_key(ui, s->tasks[i].id) {
                task_row(ui, &s->tasks[i]);
            }
        }
    }
}

int main(void)
{
    static struct state state;
    add(&state, "Try the new API");
    add(&state, "Scroll this list");
    add(&state, "Press Enter to add");
    add(&state, "Tab to the input");
    add(&state, "Drag the corner");
    add(&state, "Switch themes");
    sw_app app = {
        .name = "tasks",
        .width = 340,
        .height = 260,
        .draw = draw,
        .state = &state,
    };
    return sw_run(&app);
}
`,
	},
	{
		name: "Drawing",
		note: "Core drawing: reserve space, then fill, clip and write in it. Coordinates start at the space's corner.",
		code: String.raw`static int level = 60;

/* A pill that fills up, with its text centred. */
static void meter(sw_ui *ui, int percent, sw_color role)
{
    char text[8];
    snprintf(text, sizeof text, "%d%%", percent);

    sw_rect r = sw_space(ui, 200, 40);
    sw_clip(ui, r, 20) {
        sw_fill(ui, r, 0, sw_c.base_300);
        sw_fill(ui, (sw_rect){ 0, 0, r.w * percent / 100, r.h }, 0, role);
    }
    sw_text(ui, (r.w - sw_text_width(ui, text)) / 2,
            (r.h - sw_text_height(ui)) / 2, text,
            percent > 50 ? sw_c.primary_content : sw_c.base_content);
}

static void draw(sw_ui *ui, void *data)
{
    sw_div(ui, sw_s.p(4), sw_s.gap(3)) {
        meter(ui, level, level > 80 ? sw_c.warning : sw_c.primary);
        sw_div(ui, sw_s.flex_row, sw_s.justify.between) {
            if (sw_btn(ui, "-", sw_s.sm, sw_s.disabled(level == 0)))
                level -= 10;
            if (sw_btn(ui, "+", sw_s.sm, sw_s.disabled(level == 100)))
                level += 10;
        }
    }
}
`,
	},
	{
		name: "Responsive",
		note: "Drag the divider beside this editor. The tiles go from four across to two at 640 px, and the cards stack at 480 px.",
		fill: true,
		code: String.raw`#include "swan.h"

static void tile(sw_ui *ui, const char *name, const char *value)
{
    sw_div(ui, sw_s.p(3), sw_s.gap(1), sw_s.bg.base_200, sw_s.rounded.lg) {
        sw_label(ui, name, sw_s.text.muted, sw_s.text.xs);
        sw_label(ui, value, sw_s.text.xl, sw_s.font.bold);
    }
}

static void disk(sw_ui *ui, const char *name, const char *used,
                 const char *size)
{
    sw_div(ui, sw_s.flex_row, sw_s.justify.between) {
        sw_label(ui, name);
        // Hide what doesn't fit, with a plain if.
        if (sw_sm(ui))
            sw_label(ui, size, sw_s.text.muted);
        sw_label(ui, used, sw_s.font.bold);
    }
}

static void draw(sw_ui *ui, void *data)
{
    const sw_style card = SW_STYLE(sw_s.p(4), sw_s.flex_1, sw_s.bg.base_200,
                                   sw_s.rounded.lg);

    // grid-cols-2 sm:grid-cols-4
    sw_div(ui, sw_s.grid_cols(sw_sm(ui) ? 4 : 2)) {
        tile(ui, "CPU", "37%");
        tile(ui, "Memory", "9.1 GB");
        tile(ui, "Network", "2.4 MB/s");
        tile(ui, "Load", "1.08");
    }

    // flex-col xs:flex-row
    sw_div(ui, sw_xs(ui) ? sw_s.flex_row : sw_s.flex_col, sw_s.grow(1)) {
        sw_div(ui, card) {
            sw_label(ui, "Disks", sw_s.font.bold);
            disk(ui, "/", "61%", "512 GB");
            disk(ui, "/home", "84%", "2 TB");
        }
        sw_div(ui, card) {
            sw_label(ui, "Updates", sw_s.font.bold);
            sw_label(ui, "12 packages", sw_s.text.muted);
            sw_spacer(ui);
            sw_btn(ui, "Install", sw_s.primary);
        }
    }
}

int main(void)
{
    sw_app app = {
        .name = "responsive",
        .width = 660,
        .height = 430,
        .draw = draw,
    };
    return sw_run(&app);
}
`,
	},
	{
		name: "Dashboard",
		note: "The layout of showcase/dashboard.c, with made-up numbers. Try it wide, narrow, short and tiny; below the header it scrolls.",
		fill: true,
		code: String.raw`#include "swan.h"
#include <stdio.h>

struct disk {
    const char *mount, *size;
    int used;
};

struct state {
    int cpu[24], core[8], down[24];
    struct disk disks[3];
};

// A chart from plain containers: each bar grows in proportion to its value.
static void chart(sw_ui *ui, const int *values, int count, int color) {
    sw_div(ui, sw_s.flex_row, sw_s.gap_px(2), sw_s.h(20), sw_s.grow(1)) {
        for (int i = 0; i < count; i++) {
            sw_div(ui, sw_s.flex_1, sw_s.gap(0)) {
                sw_div(ui, sw_s.grow(100 - values[i])) {
                }
                sw_div(ui, sw_s.grow(values[i]), sw_s.bg_color(color),
                       sw_s.rounded.px(2)) {
                }
            }
        }
    }
}

static void meter(sw_ui *ui, const char *name, const char *value, int percent) {
    sw_div(ui, sw_s.gap(1)) {
        sw_div(ui, sw_s.flex_row, sw_s.justify.between) {
            sw_label(ui, name);
            sw_label(ui, value, sw_s.text.muted);
        }
        sw_div(ui, sw_s.flex_row, sw_s.gap(0), sw_s.h_px(6), sw_s.bg.base_300,
               sw_s.rounded.full) {
            sw_div(ui, sw_s.grow(percent), sw_s.rounded.full,
                   sw_s.bg_color(percent >= 85 ? sw_c.warning : sw_c.primary)) {
            }
            sw_div(ui, sw_s.grow(100 - percent)) {
            }
        }
    }
}

static void title(sw_ui *ui, const char *name, const char *note) {
    sw_div(ui, sw_s.flex_row, sw_s.justify.between) {
        sw_label(ui, name, sw_s.font.bold);
        sw_label(ui, note, sw_s.text.muted);
    }
}

static void tile(sw_ui *ui, const char *name, const char *value,
                 const char *detail) {
    sw_div(ui, sw_s.p(3), sw_s.gap(1), sw_s.bg.base_200, sw_s.rounded.xl) {
        sw_label(ui, name, sw_s.text.muted);
        sw_label(ui, value, sw_s.text.xl, sw_s.font.bold);
        if (sw_xs(ui)) {
            sw_label(ui, detail, sw_s.text.muted, sw_s.text.xs);
        }
    }
}

static void header(sw_ui *ui) {
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_label(ui, "atlas", sw_s.text.xl, sw_s.font.bold);
        if (sw_sm(ui)) {
            sw_label(ui, "Linux 7.3 · up 4 days", sw_s.text.muted);
        }
        sw_spacer(ui);
        sw_label(ui, "14:32", sw_s.text.lg, sw_s.font.bold);
        if (sw_btn(ui, sw_theme_name(ui), sw_s.sm, sw_s.outline)) {
            sw_next_theme(ui);
        }
    }
}

static void draw_tiny(sw_ui *ui) {
    sw_div(ui, sw_s.grow(1), sw_s.gap(0), sw_s.items.center,
           sw_s.justify.center) {
        sw_label(ui, "37%", sw_s.text.xl, sw_s.font.bold);
        sw_label(ui, "CPU", sw_s.text.muted, sw_s.text.xs);
    }
}

static void draw(sw_ui *ui, void *data) {
    struct state *s = data;
    const sw_style card =
        SW_STYLE(sw_s.p(4), sw_s.bg.base_200, sw_s.rounded.xl);

    if (sw_tiny(ui)) {
        draw_tiny(ui);
        return;
    }

    header(ui);
    // Everything below the header scrolls when it doesn't fit.
    sw_div(ui, sw_s.flex_1, sw_s.gap(3), sw_s.overflow_y_auto) {
        sw_div(ui, sw_s.grid_cols(sw_md(ui) ? 4 : 2), sw_s.gap(3)) {
            tile(ui, "CPU", "37%", "54 C package");
            tile(ui, "Memory", "58%", "18.1 of 31.2 GiB");
            tile(ui, "Network", "2.4 MB/s", "310 kB/s up");
            tile(ui, "Load", "1.08", "5m 0.94, 15m 0.81");
        }

        sw_div(ui, sw_sm(ui) ? sw_s.flex_row : sw_s.flex_col, sw_s.gap(3),
               sw_s.grow(1)) {
            sw_div(ui, card, sw_s.grow(2)) {
                title(ui, "CPU usage", "2 min");
                chart(ui, s->cpu, 24, sw_c.primary);
            }
            sw_div(ui, card, sw_s.grow(1)) {
                title(ui, "Per core", "2 over 50%");
                chart(ui, s->core, 8, sw_c.primary);
            }
        }

        sw_div(ui, sw_lg(ui) ? sw_s.flex_row : sw_s.flex_col, sw_s.gap(3),
               sw_s.grow(1)) {
            sw_div(ui, card, sw_s.grow(1)) {
                title(ui, "Network", "down");
                chart(ui, s->down, 24, sw_c.accent);
            }
            sw_div(ui, sw_xs(ui) ? sw_s.flex_row : sw_s.flex_col, sw_s.gap(3),
                   sw_s.grow(1)) {
                sw_div(ui, card, sw_s.flex_1) {
                    title(ui, "Memory", "31.2 GiB");
                    meter(ui, "Used", "18.1 GiB", 58);
                    meter(ui, "Swap", "0.4 GiB", 5);
                }
                sw_div(ui, card, sw_s.flex_1) {
                    title(ui, "Disks", "3 mounted");
                    for (int i = 0; i < 3; i++) {
                        const struct disk *d = &s->disks[i];
                        meter(ui, d->mount, d->size, d->used);
                    }
                }
            }
        }
    }
}

int main(void) {
    struct state state = {
        .cpu = {22, 25, 31, 28, 24, 35, 48, 62, 71, 66, 52, 44,
                38, 33, 41, 57, 63, 49, 36, 30, 27, 34, 40, 37},
        .core = {42, 18, 71, 25, 33, 58, 12, 37},
        .down = {5, 8, 6,  12, 30, 55, 72, 80, 64, 40, 22, 15,
                 9, 7, 11, 26, 48, 61, 58, 35, 20, 14, 18, 24},
        .disks = {{"/", "512 GB", 61},
                  {"/home", "2 TB", 87},
                  {"/boot", "1 GB", 23}},
    };
    sw_app app = {
        .name = "dashboard",
        .width = 1080,
        .height = 720,
        .state = &state,
        .draw = draw,
    };
    return sw_run(&app);
}
`,
	},
	{
		name: "Tiny window",
		note: "Make the window very small: under 256 px wide or 180 px tall, it shows only the number that matters.",
		fill: true,
		code: String.raw`#include "swan.h"

// The tiny version: just the number that matters.
static void draw_tiny(sw_ui *ui) {
    sw_div(ui, sw_s.grow(1), sw_s.gap(0), sw_s.items.center,
           sw_s.justify.center) {
        sw_label(ui, "61%", sw_s.text.xl, sw_s.font.bold);
        sw_label(ui, "CPU", sw_s.text.muted, sw_s.text.xs);
    }
}

static void tile(sw_ui *ui, const char *name, const char *value) {
    sw_div(ui, sw_s.p(3), sw_s.gap(1), sw_s.bg.base_200, sw_s.rounded.lg) {
        sw_label(ui, name, sw_s.text.muted, sw_s.text.xs);
        sw_label(ui, value, sw_s.text.xl, sw_s.font.bold);
    }
}

static void draw(sw_ui *ui, void *data) {
    if (sw_tiny(ui)) {
        draw_tiny(ui);
        return;
    }

    sw_div(ui, sw_s.grid_cols(sw_sm(ui) ? 4 : 2)) {
        tile(ui, "CPU", "61%");
        tile(ui, "Memory", "9.1 GB");
        tile(ui, "Network", "2.4 MB/s");
        tile(ui, "Load", "1.08");
    }
}

int main(void) {
    sw_app app = {
        .name = "system",
        .width = 660,
        .height = 300,
        .draw = draw,
    };
    return sw_run(&app);
}
`,
	},
	{
		name: "Labels",
		note: "What a label can do: colours, text, padding, corners, and where it sits.",
		code: String.raw`const sw_style badge = SW_STYLE(sw_s.px(2), sw_s.py(0.5), sw_s.rounded.full,
                                sw_s.text.xs, sw_s.font.bold);

sw_label(ui, "Deployments", sw_s.text._2xl, sw_s.font.bold);
sw_label(ui, "Muted text for the details", sw_s.text.muted);

// Side by side, each label is as wide as its text.
sw_div(ui, sw_s.flex_row, sw_s.items.center) {
    sw_label(ui, "Live", badge, sw_s.bg.success);
    sw_label(ui, "Queued", badge, sw_s.bg.warning);
    sw_label(ui, "Failed", badge, sw_s.bg.error);
    sw_label(ui, "Draft", badge, sw_s.bg.base_300);
}

// Stacked, a label stretches, so its background fills the width.
sw_label(ui, "A banner across the window", sw_s.p(3), sw_s.rounded.lg,
         sw_s.bg.primary, sw_s.text.center);

// Labels with a fixed or shared width line up like a table.
sw_div(ui, sw_s.p(3), sw_s.gap(1), sw_s.rounded.lg, sw_s.bg.base_200) {
    sw_div(ui, sw_s.flex_row) {
        sw_label(ui, "Region", sw_s.w(24), sw_s.text.muted);
        sw_label(ui, "eu-west", sw_s.flex_1, sw_s.text.right);
    }
    sw_div(ui, sw_s.flex_row) {
        sw_label(ui, "Uptime", sw_s.w(24), sw_s.text.muted);
        sw_label(ui, "99.98%", sw_s.flex_1, sw_s.text.right,
                 sw_s.text.success);
    }
}
`,
	},
	{
		name: "Layout sampler",
		note: "Growing, justifying and aligning. Turn on Inspect and point at the boxes.",
		code: String.raw`const sw_style box = SW_STYLE(sw_s.p(2), sw_s.rounded.md, sw_s.bg.base_200);

sw_label(ui, "grow(1) and grow(2)", sw_s.text.muted, sw_s.text.xs);
sw_div(ui, sw_s.flex_row, sw_s.w(80)) {
    sw_label(ui, "one", box, sw_s.grow(1));
    sw_label(ui, "two", box, sw_s.grow(2), sw_s.bg.primary);
}

sw_label(ui, "justify.between", sw_s.text.muted, sw_s.text.xs);
sw_div(ui, sw_s.flex_row, box, sw_s.justify.between, sw_s.items.center) {
    sw_btn(ui, "Small", sw_s.sm);
    sw_btn(ui, "Default");
    sw_btn(ui, "Large", sw_s.lg);
}

sw_label(ui, "a sidebar and equal columns", sw_s.text.muted, sw_s.text.xs);
sw_div(ui, sw_s.flex_row, sw_s.h(28)) {
    sw_div(ui, box, sw_s.w(24)) {
        sw_label(ui, "Sidebar", sw_s.font.bold);
        sw_spacer(ui);
        sw_label(ui, "v0.1", sw_s.text.muted);
    }
    sw_div(ui, box, sw_s.flex_1, sw_s.items.center, sw_s.justify.center) {
        sw_label(ui, "centred");
    }
    sw_div(ui, box, sw_s.flex_1, sw_s.items.end) {
        sw_label(ui, "end");
        sw_btn(ui, "Error", sw_s.error, sw_s.outline, sw_s.sm);
        sw_btn(ui, "Pill", sw_s.accent, sw_s.rounded.full, sw_s.sm);
    }
}
`,
	},
	{
		name: "Blank",
		note: "Start from nothing. Type sw_s. or sw_c. to see what's there.",
		code: String.raw`sw_div(ui, sw_s.p(4)) {
    sw_label(ui, "Hello");
}
`,
	},
];
