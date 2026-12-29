/* A picture viewer. Run it from this folder, or name your own PNG, JPEG and
 * SVG files: pictures one.jpg two.png */
#include "swan-icons.h"
#include "swan.h"

/* This one is in the program itself, so it is there wherever you run it. */
SW_IMAGE(pond, "../docs/gallery/swan.png");

static char *ours[] = {
    "../docs/gallery/nebula.png",
    "../docs/gallery/glow.png",
    "../docs/gallery/editor.png",
    "../docs/gallery/swan-monitor.png",
};

struct viewer {
    char **paths;
    int count;
    int picked; /* 0 is the pond, then the paths */
    bool whole;
};

static void show(sw_ui *ui, const struct viewer *v) {
    sw_style fit = v->whole ? sw_s.object_contain : sw_s.object_cover;

    if (v->picked == 0)
        sw_img(ui, pond, sw_s.w_full, sw_s.flex_1, sw_s.rounded.lg, fit);
    else
        sw_img(ui, v->paths[v->picked - 1], sw_s.w_full, sw_s.flex_1,
               sw_s.rounded.lg, fit);
}

/* A small one to click on, with an edge if it is the one above. */
static void thumbnail(sw_ui *ui, struct viewer *v, int i) {
    const char *name = i ? v->paths[i - 1] : "The pond";
    sw_pointer p;

    sw_key(ui, i)
        sw_div(ui, sw_s.pointer(&p), sw_s.title(name), sw_s.p_px(2),
               sw_s.rounded.lg,
               i == v->picked ? sw_s.bg.primary : sw_s.bg.base_300) {
            if (i == 0)
                sw_img(ui, pond, sw_s.w(18), sw_s.h(12), sw_s.rounded.md);
            else
                sw_img(ui, name, sw_s.w(18), sw_s.h(12), sw_s.rounded.md);
        }
    if (p.clicked)
        v->picked = i;
}

static void draw(sw_ui *ui, void *data) {
    struct viewer *v = data;

    sw_div(ui, sw_s.flex_1) {
        show(ui, v);
        sw_div(ui, sw_s.flex_row, sw_s.items.center) {
            sw_div(ui, sw_s.flex_row, sw_s.flex_1) {
                for (int i = 0; i <= v->count; i++)
                    thumbnail(ui, v, i);
            }
            if (sw_btn(
                    ui, "",
                    sw_s.icon(v->whole ? sw_icon_maximize : sw_icon_minimize),
                    sw_s.title(v->whole ? "Fill" : "Show all of it")))
                v->whole = !v->whole;
        }
    }
}

int main(int argc, char **argv) {
    struct viewer v = { ours, sizeof ours / sizeof *ours, 0, false };

    if (argc > 1) {
        v = (struct viewer){ argv + 1, argc - 1, 1, false };
    }
    return sw_run(&(sw_app){
        .name = "pictures",
        .width = 520,
        .height = 420,
        .state = &v,
        .draw = draw,
    });
}
