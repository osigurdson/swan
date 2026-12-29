/* A music player's controls: icon buttons, sliders and a list of songs. It
 * makes no sound. */
#include "swan-icons.h"
#include "swan.h"

static const struct {
    const char *title, *artist;
} songs[] = {
    { "Swan Dive", "The Paper Lakes" },
    { "Slow Water", "The Paper Lakes" },
    { "First Ferry Home", "Harbour Lights" },
};
#define SONGS ((int)(sizeof songs / sizeof *songs))

struct player {
    int song, position, volume;
    bool playing, liked[SONGS];
};

static void skip(struct player *p, int by) {
    p->song = (p->song + by + SONGS) % SONGS;
    p->position = 0;
}

static void draw(sw_ui *ui, void *data) {
    struct player *p = data;
    bool *liked = &p->liked[p->song];

    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_div(ui, sw_s.flex_1, sw_s.gap(1)) {
            sw_label(ui, songs[p->song].title, sw_s.text.xl, sw_s.font.bold);
            sw_label(ui, songs[p->song].artist, sw_s.text.muted);
        }
        if (sw_btn(ui, "", sw_s.icon(swc_icon_heart),
                   *liked ? sw_s.bg.accent : sw_s.ghost))
            *liked = !*liked;
    }

    sw_range(ui, &p->position, sw_s.w_full);

    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        if (sw_btn(ui, "", sw_s.icon(swc_icon_skip_back), sw_s.ghost))
            skip(p, -1);
        if (sw_btn(ui, p->playing ? "Pause" : "Play", sw_s.bg.primary,
                   sw_s.icon(p->playing ? swc_icon_pause : swc_icon_play)))
            p->playing = !p->playing;
        if (sw_btn(ui, "", sw_s.icon(swc_icon_skip_forward), sw_s.ghost))
            skip(p, 1);

        sw_spacer(ui);
        swc_icon(ui, swc_icon_volume_2, sw_s.sm, sw_s.text.muted);
        sw_range(ui, &p->volume, sw_s.w(24));
    }
}

int main(void) {
    struct player player = {
        .position = 35,
        .volume = 70,
        .playing = true,
        .liked = { true },
    };
    sw_app app = {
        .name = "player",
        .width = 380,
        .draw = draw,
        .state = &player,
    };
    return sw_run(&app);
}
