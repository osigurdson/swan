/* A little 4-track step sequencer, in the shape of a DAW, that plays a song.
 *
 * The song is a short techno loop: a rolling bass line alone, then a
 * four-on-the-floor groove, then a busier peak. Three sections, each a
 * 16-step pattern, played in the order in song[].
 *
 * swan draws; sound comes from PulseAudio (or PipeWire's PulseAudio
 * server). An audio thread runs the sequencer at 48 kHz and synthesises the
 * instruments; tick reads its playhead for the UI. The two threads share
 * the state under one lock. Without a sound server it still runs, silently.
 *
 * swan-pkg: libpulse-simple */
#define _POSIX_C_SOURCE 200809L
#include "swan.h"
#include <math.h>
#include <pthread.h>
#include <pulse/error.h>
#include <pulse/simple.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define TRACKS 4
#define STEPS 16
#define BASS 3 /* the track with notes */

enum section { INTRO, VERSE, CHORUS, SECTIONS };
static const char *const section_names[SECTIONS] = { "Intro", "Groove",
                                                     "Peak" };

/* The song: a bar of each section, in order, then it loops. */
static const enum section song[] = { INTRO,  INTRO,  VERSE, VERSE,
                                     CHORUS, CHORUS, VERSE, VERSE,
                                     CHORUS, CHORUS, INTRO };
#define BARS (int)(sizeof song / sizeof song[0])

/* Notes are semitones above low E (82.4 Hz), named as on a bass. */
static const char *const note_names[12] = { "E",  "F", "F#", "G",  "G#", "A",
                                            "A#", "B", "C",  "C#", "D",  "D#" };

struct track {
    const char *name;
    sw_color color;
    bool steps[SECTIONS][STEPS];
    bool mute, solo;
    int volume;  /* 0 to 100 */
    float level; /* meter, 0 to 100, jumps on a hit and falls away */
};

struct daw {
    struct track tracks[TRACKS];
    signed char notes[SECTIONS][STEPS]; /* the bass note for each step */
    bool playing;
    int bpm;
    int bar;         /* the bar of song[] under the playhead */
    int step;        /* the step under the playhead */
    uint32_t edits;  /* pattern, mixer or tempo changed */
    uint32_t meters; /* meter refreshes between steps */
    int meter_ticks; /* ticks since the last meter redraw */
    double clock_now;
    double started; /* seconds, when play was pressed (silent mode) */

    /* Audio. lock guards everything above and below it. */
    pthread_mutex_t lock;
    pthread_t thread;
    pa_simple *pa; /* NULL without a sound server: silent mode */
    bool quit;
    int audio_bar, audio_step; /* what the audio is playing */
    int until_next;            /* samples until the next step */
    int voice[TRACKS]; /* samples since each track's last hit, -1 if none */
    int tail[TRACKS];  /* the hit before, fading out under a new one */
    int fade[TRACKS];  /* samples of that fade left */
    int pitch[TRACKS], tail_pitch[TRACKS]; /* bass note indices */
    unsigned seed[TRACKS];                 /* noise for each track */
};

static double now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static float note_hz(int note) {
    return 82.41f * powf(2, (float)note / 12);
}

static bool audible(const struct daw *daw, const struct track *t) {
    bool any_solo = false;
    for (int i = 0; i < TRACKS; i++) {
        any_solo |= daw->tracks[i].solo;
    }
    return !t->mute && (!any_solo || t->solo);
}

/* The instruments: one sample, t seconds into a hit. */

static float noise(unsigned *seed) {
    *seed = *seed * 1103515245u + 12345u;
    return (float)((*seed >> 16) & 0x7fff) / 16384.0f - 1;
}

static float hit(int track, float t, float hz, unsigned *seed) {
    switch (track) {
    case 0: /* kick: a falling sine */
        return sinf(6.283f * (50 * t + 5 * (1 - expf(-t * 20)))) *
               expf(-t * 10);
    case 1: /* snare: noise and a short tone */
        return (0.7f * noise(seed) + 0.3f * sinf(6.283f * 180 * t)) *
               expf(-t * 20);
    case 2: /* hats: a short burst of noise */
        return 0.4f * noise(seed) * expf(-t * 80);
    default: { /* bass: a filtered pluck, an octave down */
        /* The cutoff starts high and falls fast: the squelch. Each
         * harmonic of a sawtooth passes a 24 dB low pass with a little
         * resonance at the cutoff, so there's no filter state and no
         * aliasing. */
        float f0 = hz / 2;
        float cutoff = f0 * (1.5f + 14 * expf(-t * 18));
        float x = 0;
        for (int h = 1; h <= 16; h++) {
            float f = f0 * (float)h, r = f / cutoff;
            float pass =
                1 / (1 + r * r * r * r) + 0.6f * expf(-(r - 1) * (r - 1) * 8);
            x += pass * sinf(6.283f * f * t) / (float)h;
        }
        float attack = t < 0.002f ? t / 0.002f : 1;
        return 0.5f * tanhf(1.5f * x) * attack * expf(-t * 6);
    }
    }
}

/* The audio thread: the sequencer and the synth, a block at a time. */
#define AUDIO_RATE 48000
#define BLOCK 256
enum { FADE = AUDIO_RATE / 100 /* 10 ms */ };

/* One sample of a hit *at samples in, and step it on. Hits last a second,
 * fading out over the last 50 ms so they end without a click. */
static float voice(struct daw *daw, int k, int *at, int note, float gain) {
    if (*at < 0) {
        return 0;
    }
    float t = (float)*at / AUDIO_RATE;
    if (t >= 1) {
        *at = -1;
        return 0;
    }
    float end = t > 0.95f ? (1 - t) / 0.05f : 1;
    int sample = (*at)++;
    if (k == BASS) {
        /* Cache the first quarter second of each pluck as it plays.
         * Only the audio thread uses this. Gain and fades vary per hit. */
        static float pluck[12][AUDIO_RATE / 4];
        static int length[12];
        if (sample < length[note]) {
            return gain * end * pluck[note][sample];
        }
        float value = hit(k, t, note_hz(note), &daw->seed[k]);
        if (sample < AUDIO_RATE / 4) {
            pluck[note][sample] = value;
            length[note] = sample + 1;
        }
        return gain * end * value;
    }
    return gain * end * hit(k, t, 0, &daw->seed[k]);
}

/* Move to the next step, and start the hits on it. */
static void next_step(struct daw *daw) {
    if (++daw->audio_step >= STEPS) {
        daw->audio_step = 0;
        daw->audio_bar = (daw->audio_bar + 1) % BARS;
    }
    enum section section = song[daw->audio_bar];
    for (int k = 0; k < TRACKS; k++) {
        struct track *t = &daw->tracks[k];
        if (!t->steps[section][daw->audio_step] || !audible(daw, t)) {
            continue;
        }
        /* Fade the old hit out rather than cut it: no click. */
        daw->tail[k] = daw->voice[k];
        daw->tail_pitch[k] = daw->pitch[k];
        daw->fade[k] = FADE;
        daw->voice[k] = 0;
        daw->pitch[k] = daw->notes[section][daw->audio_step];
        t->level = (float)t->volume;
    }
}

static void *audio_main(void *data) {
    struct daw *daw = data;
    float out[BLOCK];
    int error;

    for (;;) {
        pthread_mutex_lock(&daw->lock);
        if (daw->quit) {
            pthread_mutex_unlock(&daw->lock);
            break;
        }
        int step_samples = AUDIO_RATE * 60 / daw->bpm / 4;
        for (int i = 0; i < BLOCK; i++) {
            if (daw->playing && --daw->until_next <= 0) {
                next_step(daw);
                daw->until_next += step_samples;
            }
            float mix = 0;
            for (int k = 0; k < TRACKS; k++) {
                float gain = (float)daw->tracks[k].volume / 100;
                mix += voice(daw, k, &daw->voice[k], daw->pitch[k], gain);
                if (daw->fade[k] > 0) {
                    float f = (float)daw->fade[k]-- / FADE;
                    mix += voice(daw, k, &daw->tail[k], daw->tail_pitch[k],
                                 gain * f);
                }
            }
            out[i] = tanhf(mix * 0.6f);
        }
        pthread_mutex_unlock(&daw->lock);
        /* Blocks until the sound server wants more: this is the clock. */
        if (pa_simple_write(daw->pa, out, sizeof out, &error) < 0) {
            fprintf(stderr, "daw: lost the sound server: %s\n",
                    pa_strerror(error));
            break;
        }
    }
    return NULL;
}

static void audio_start(struct daw *daw) {
    pa_sample_spec spec = {
        .format = PA_SAMPLE_FLOAT32LE,
        .rate = AUDIO_RATE,
        .channels = 1,
    };
    /* About 40 ms buffered: low enough that clicks feel immediate. */
    pa_buffer_attr buffer = {
        .maxlength = (uint32_t)-1,
        .tlength = AUDIO_RATE / 25 * sizeof(float),
        .prebuf = (uint32_t)-1,
        .minreq = (uint32_t)-1,
        .fragsize = (uint32_t)-1,
    };
    int error;

    for (int k = 0; k < TRACKS; k++) {
        daw->voice[k] = -1;
        daw->tail[k] = -1;
        daw->seed[k] = (unsigned)k + 1;
    }
    daw->pa = pa_simple_new(NULL, "swan daw", PA_STREAM_PLAYBACK, NULL, "song",
                            &spec, NULL, &buffer, &error);
    if (!daw->pa) {
        fprintf(stderr, "daw: no sound (%s); playing silently\n",
                pa_strerror(error));
        return;
    }
    if (pthread_create(&daw->thread, NULL, audio_main, daw) != 0) {
        pa_simple_free(daw->pa);
        daw->pa = NULL;
    }
}

static void audio_stop(struct daw *daw) {
    if (!daw->pa) {
        return;
    }
    pthread_mutex_lock(&daw->lock);
    daw->quit = true;
    pthread_mutex_unlock(&daw->lock);
    pthread_join(daw->thread, NULL);
    pa_simple_free(daw->pa);
}

/* Start playing from a bar of the song. */
static void play_from(struct daw *daw, int bar) {
    daw->playing = true;
    daw->started = daw->clock_now;
    daw->bar = daw->audio_bar = bar;
    daw->step = 0;
    daw->audio_step = -1;
    daw->until_next = 0;
}

/* Move the playhead (from the audio, or the clock when silent), and let
 * the meters fall. */
static bool tick(sw_io *io, void *data) {
    (void)io;
    struct daw *daw = data;
    bool changed = false;

    pthread_mutex_lock(&daw->lock);
    daw->clock_now = now();
    if (daw->playing && daw->pa) {
        if (daw->audio_step >= 0 &&
            (daw->audio_step != daw->step || daw->audio_bar != daw->bar)) {
            daw->step = daw->audio_step;
            daw->bar = daw->audio_bar;
            changed = true;
        }
    } else if (daw->playing) {
        double step_seconds = 60.0 / daw->bpm / 4; /* sixteenths */
        long steps = (long)((daw->clock_now - daw->started) / step_seconds);
        int step = (int)(steps % STEPS);
        if (step != daw->step) {
            daw->step = step;
            daw->bar = (int)((steps / STEPS) % BARS);
            changed = true;
        }
    }
    /* Show hits immediately with the playhead. Between steps, refresh
     * the meters every 60 ms while keeping the same decay per tick. */
    bool falling = false;
    for (int i = 0; i < TRACKS; i++) {
        struct track *t = &daw->tracks[i];
        if (t->level > 0.5f) {
            t->level *= 0.8f;
            falling = true;
        } else {
            changed |= t->level > 0;
            t->level = 0;
        }
    }
    if (changed || (falling && ++daw->meter_ticks >= 3)) {
        daw->meter_ticks = 0;
        daw->meters++;
        changed = true;
    }
    pthread_mutex_unlock(&daw->lock);
    return changed;
}

/* The UI. */

/* Switch to the theme after the current one, back to the first after the
 * last. */
static void next_theme(sw_ui *ui) {
    const char *current = sw_theme_name(ui), *name;
    int i = 0;

    while ((name = sw_theme_at(i)) && strcmp(name, current) != 0) {
        i++;
    }
    name = sw_theme_at(i + 1);
    sw_set_theme(ui, name ? name : sw_theme_at(0));
}

/* The waveform and position change on steps, edits and play/stop. */
static uint32_t position_version(const struct daw *daw) {
    return (daw->edits * BARS + daw->bar) * (STEPS + 1) +
           (daw->playing ? daw->step : STEPS);
}

static void transport(sw_ui *ui, struct daw *daw) {
    char bpm[16], position[32];

    snprintf(bpm, sizeof bpm, "%d BPM", daw->bpm);
    snprintf(position, sizeof position, "%s %d.%d",
             section_names[song[daw->bar]], daw->step / 4 + 1,
             daw->step % 4 + 1);

    sw_div(ui, sw_s.flex_row, sw_s.cache(position_version(daw)), sw_s.px(3),
           sw_s.py(2), sw_s.items.center, sw_s.bg.base_200, sw_s.rounded.lg) {
        sw_label(ui, "03 - Cygnus FX", sw_s.text.lg, sw_s.font.bold);
        sw_spacer(ui);
        /* Shows the theme; click for the next one. */
        if (sw_btn(ui, sw_theme_name(ui), sw_s.sm, sw_s.ghost)) {
            next_theme(ui);
        }
        if (sw_btn(ui, daw->playing ? "Stop" : "Play",
                   daw->playing ? sw_s.error : sw_s.success)) {
            if (daw->playing) {
                daw->playing = false;
            } else {
                play_from(daw, 0);
            }
        }
        sw_div(ui, sw_s.flex_row, sw_s.gap(1), sw_s.items.center) {
            if (sw_btn(ui, "-", sw_s.sm, sw_s.ghost, sw_s.w(7)) &&
                daw->bpm > 60) {
                daw->bpm -= 5;
                daw->edits++;
            }
            sw_label(ui, bpm, sw_s.w(16));
            if (sw_btn(ui, "+", sw_s.sm, sw_s.ghost, sw_s.w(7)) &&
                daw->bpm < 200) {
                daw->bpm += 5;
                daw->edits++;
            }
        }
        sw_label(ui, position, sw_s.w(22.5), sw_s.text.muted);
    }
}

/* The song as a row of sections; click one to play from there. */
static void arrangement(sw_ui *ui, struct daw *daw) {
    sw_div(ui, sw_s.flex_row, sw_s.cache(daw->bar), sw_s.gap(1),
           sw_s.items.center) {
        sw_label(ui, "Song", sw_s.w(12), sw_s.text.muted);
        for (int b = 0; b < BARS; b++) {
            bool here = b == daw->bar;
            if (sw_btn(ui, section_names[song[b]], sw_s.sm, sw_s.flex_1,
                       here ? sw_s.primary : sw_s.bg.base_200)) {
                play_from(daw, b);
            }
        }
    }
}

/* Name, mute and solo, volume, and a meter. */
static void track_header(sw_ui *ui, struct daw *daw, struct track *t) {
    char volume[8];

    snprintf(volume, sizeof volume, "%d", t->volume);
    sw_div(ui, sw_s.w(47.5), sw_s.gap(1.5)) {
        sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.gap(1)) {
            sw_label(ui, t->name, sw_s.font.bold, sw_s.text_color(t->color),
                     sw_s.flex_1);
            if (sw_btn(ui, "M", sw_s.sm, sw_s.w(7),
                       t->mute ? sw_s.warning : sw_s.ghost)) {
                t->mute = !t->mute;
                daw->edits++;
            }
            if (sw_btn(ui, "S", sw_s.sm, sw_s.w(7),
                       t->solo ? sw_s.info : sw_s.ghost)) {
                t->solo = !t->solo;
                daw->edits++;
            }
        }
        sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.gap(1)) {
            if (sw_btn(ui, "-", sw_s.sm, sw_s.ghost, sw_s.w(6)) &&
                t->volume > 0) {
                t->volume -= 10;
                daw->edits++;
            }
            sw_progress(
                ui, (float)t->volume, sw_s.flex_1,
                sw_s.bg_color(audible(daw, t) ? t->color : sw_c.neutral));
            if (sw_btn(ui, "+", sw_s.sm, sw_s.ghost, sw_s.w(6)) &&
                t->volume < 100) {
                t->volume += 10;
                daw->edits++;
            }
            sw_label(ui, volume, sw_s.w(7), sw_s.text.xs, sw_s.text.muted);
        }
        sw_div(ui, sw_s.cache(daw->meters)) {
            sw_progress(ui, t->level, sw_s.w_full, sw_s.sm, sw_s.bg.success);
        }
    }
}

/* The centre pad toggles the step. Pitch edits also work on rests. */
static void bass_step(sw_ui *ui, struct daw *daw, enum section section, int i,
                      sw_style look, sw_style shape) {
    bool *on = &daw->tracks[BASS].steps[section][i];
    signed char *note = &daw->notes[section][i];
    int delta = 0;

    sw_div(ui, sw_s.gap_px(1), sw_s.w(6.5)) {
        if (sw_btn(ui, "+", sw_s.ghost, sw_s.h(5), sw_s.text.xs)) {
            delta = 1;
        }
        if (sw_btn(ui, note_names[*note], look, shape, sw_s.h(6),
                   sw_s.rounded.sm, sw_s.text.xs,
                   *on ? sw_s.font.bold : sw_s.text.muted)) {
            *on = !*on;
            daw->edits++;
        }
        if (sw_btn(ui, "-", sw_s.ghost, sw_s.h(5), sw_s.text.xs)) {
            delta = -1;
        }
    }
    if (delta) {
        *note = (signed char)((*note + delta + 12) % 12);
        daw->edits++;
    }
}

/* The current section's 16 steps, in four groups of four. */
static void track_steps(sw_ui *ui, struct daw *daw, int k) {
    struct track *t = &daw->tracks[k];
    enum section section = song[daw->bar];

    sw_div(ui, sw_s.flex_row, sw_s.gap(3), sw_s.items.center) {
        for (int beat = 0; beat < 4; beat++) {
            int active =
                daw->playing && daw->step / 4 == beat ? daw->step % 4 + 1 : 0;
            sw_div(ui, sw_s.flex_row, sw_s.cache(active), sw_s.gap(1)) {
                for (int i = beat * 4; i < beat * 4 + 4; i++) {
                    bool here = daw->playing && daw->step == i;
                    bool on = t->steps[section][i];
                    /* On: the track's colour. Under the
                     * playhead: white if on, an outline if
                     * off. */
                    sw_style look =
                        on ? sw_s.bg_color(here ? sw_c.base_content : t->color)
                        : here ? sw_s.bg.base_content
                               : sw_s.bg.base_300;
                    sw_style shape =
                        here && !on ? sw_s.outline : sw_s.rounded.sm;
                    if (k == BASS) {
                        bass_step(ui, daw, section, i, look, shape);
                    } else if (sw_btn(ui, "", look, shape, sw_s.w(6.5),
                                      sw_s.h(8.5), sw_s.rounded.sm,
                                      sw_s.text.xs)) {
                        t->steps[section][i] = !on;
                        daw->edits++;
                    }
                }
            }
        }
    }
}

/* The bar as samples, for the waveform: the same instruments at a low
 * rate, since it's only for looking at. */
#define RATE 4000
#define MAX_SAMPLES (RATE * 4) /* a bar at 60 BPM */

static int render_bar(const struct daw *daw, float *out) {
    double step_seconds = 60.0 / daw->bpm / 4;
    int count = (int)(STEPS * step_seconds * RATE);
    int step_samples = (int)(step_seconds * RATE);
    enum section section = song[daw->bar];
    unsigned seed = 1;

    for (int i = 0; i < count; i++) {
        out[i] = 0;
    }
    for (int k = 0; k < TRACKS; k++) {
        const struct track *t = &daw->tracks[k];
        if (!audible(daw, t)) {
            continue;
        }
        for (int step = 0; step < STEPS; step++) {
            if (!t->steps[section][step]) {
                continue;
            }
            float hz = note_hz(daw->notes[section][step]);
            int from = step * step_samples;
            for (int i = from; i < count && i < from + RATE / 2; i++) {
                out[i] += (float)t->volume / 100 *
                          hit(k, (float)(i - from) / RATE, hz, &seed);
            }
        }
    }
    for (int i = 0; i < count; i++) {
        out[i] = tanhf(out[i]); /* keep it within -1 to 1 */
    }
    return count;
}

/* The bar's waveform; what has played so far in the primary colour. */
/* What the bar's waveform depends on. It's only rendered again when one of
 * these changes, not on every frame: rendering it costs far more than
 * drawing the whole window. */
struct wave_key {
    int bpm, section;
    bool steps[TRACKS][STEPS], audible[TRACKS];
    signed char notes[STEPS];
    int volume[TRACKS];
};

static void master(sw_ui *ui, const struct daw *daw) {
    static float bar[MAX_SAMPLES];
    static struct wave_key cached;
    static int count = -1;
    struct wave_key key;
    enum section section = song[daw->bar];

    memset(&key, 0, sizeof key); /* padding too, for memcmp */
    key.bpm = daw->bpm;
    key.section = section;
    for (int k = 0; k < TRACKS; k++) {
        memcpy(key.steps[k], daw->tracks[k].steps[section],
               sizeof key.steps[k]);
        key.audible[k] = audible(daw, &daw->tracks[k]);
        key.volume[k] = daw->tracks[k].volume;
    }
    memcpy(key.notes, daw->notes[section], sizeof key.notes);
    if (count < 0 || memcmp(&key, &cached, sizeof key) != 0) {
        count = render_bar(daw, bar);
        cached = key;
    }
    int played = daw->playing ? count * (daw->step + 1) / STEPS : count;

    sw_div(ui, sw_s.cache(position_version(daw)), sw_s.p(2.5), sw_s.gap(1.5),
           sw_s.bg.base_200, sw_s.rounded.lg) {
        sw_label(ui, "Master", sw_s.font.bold);
        sw_div(ui, sw_s.flex_row, sw_s.gap(0)) {
            swc_waveform(ui, bar, played, sw_s.w(0), sw_s.grow(played),
                         sw_s.h(17.5), sw_s.dotted, sw_s.filled,
                         sw_s.bg.primary);
            swc_waveform(ui, bar + played, count - played, sw_s.w(0),
                         sw_s.grow(count - played), sw_s.h(17.5), sw_s.dotted,
                         sw_s.filled, sw_s.bg.neutral);
        }
    }
}

static void draw(sw_ui *ui, void *data) {
    struct daw *daw = data;

    /* Clicks change what the audio thread reads, so hold the lock. */
    pthread_mutex_lock(&daw->lock);
    transport(ui, daw);
    arrangement(ui, daw);
    for (int k = 0; k < TRACKS; k++) {
        sw_div(ui, sw_s.flex_row,
               sw_s.cache(daw->edits * SECTIONS + song[daw->bar]), sw_s.p(2.5),
               sw_s.gap(4), sw_s.items.center, sw_s.bg.base_200,
               sw_s.rounded.lg) {
            track_header(ui, daw, &daw->tracks[k]);
            track_steps(ui, daw, k);
        }
    }
    master(ui, daw);
    pthread_mutex_unlock(&daw->lock);
}

/* Patterns as strings, one character a step. Drums: x is a hit. Bass: a
 * note name, lower case for sharp (f is F#, a is A#), and . for a rest. */
static void drums(struct daw *daw, int k, enum section s, const char *steps) {
    for (int i = 0; i < STEPS; i++) {
        daw->tracks[k].steps[s][i] = steps[i] == 'x';
    }
}

static void bass(struct daw *daw, enum section s, const char *steps) {
    static const char names[] = "EFfGgAaBCcDd";
    int note = 0;

    for (int i = 0; i < STEPS; i++) {
        for (int n = 0; n < 12; n++) {
            if (steps[i] == names[n]) {
                note = n;
            }
        }
        daw->tracks[BASS].steps[s][i] = steps[i] != '.';
        daw->notes[s][i] = (signed char)note; /* rests keep the last */
    }
}

static void start(sw_io *io, void *data) {
    (void)data;
    sw_every(io, 20, tick);
}

int main(void) {
    struct daw daw = {
        .bpm = 128,
        .tracks = {
            { .name = "Kick", .color = sw_c.primary, .volume = 90 },
            { .name = "Snare", .color = sw_c.secondary, .volume = 80 },
            { .name = "Hats", .color = sw_c.accent, .volume = 50 },
            { .name = "Bass", .color = sw_c.warning, .volume = 80 },
        },
    };

    /* Intro: the bass alone, rolling on the off-beats in A minor. */
    bass(&daw, INTRO, "..A...A...A...A.");

    /* Groove: four on the floor, snare on 2 and 4, off-beat hats. */
    drums(&daw, 0, VERSE, "x...x...x...x...");
    drums(&daw, 1, VERSE, "....x.......x...");
    drums(&daw, 2, VERSE, "..x...x...x...x.");
    bass(&daw, VERSE, ".AA..AA..AA..AG.");

    /* Peak: sixteenth hats, a pickup snare, and the bass moving. */
    drums(&daw, 0, CHORUS, "x...x...x...x...");
    drums(&daw, 1, CHORUS, "....x.......x..x");
    drums(&daw, 2, CHORUS, "xxxxxxxxxxxxxxxx");
    bass(&daw, CHORUS, ".AA.CA.AGA.A.EA.");

    sw_app app = {
        .name = "Swan DAW",
        .width = 740,
        .height = 600,
        .state = &daw,
        .draw = draw,
        .start = start,
    };
    pthread_mutex_init(&daw.lock, NULL);
    const char *shot = getenv("SWAN_SHOT");
    if (!shot || !*shot)
        audio_start(&daw);
    int status = sw_run(&app);
    audio_stop(&daw);
    pthread_mutex_destroy(&daw.lock);
    return status;
}
