/* Work with something that runs by itself: a metronome with its own thread, in
 * place of an audio engine. The two sides share no data and send each other
 * messages. It makes no sound: a pause stands in for the sound card. */
#define _POSIX_C_SOURCE 200809L
#include "swan.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

/* ---- 1. The metronome, on its own thread ----
 *
 * It knows nothing about the window. All it has to do with the rest of the
 * program is two channels: commands come in, and beats go out. */

enum { RATE = 48000, TEMPO = 120 }; /* samples a second, and beats a minute */
enum { BLOCK = 256 };               /* about 5 ms of sound */

struct command {
    int tempo;
};

struct beat {
    int number;
    long frame; /* when it was, by the sound card's clock */
};

struct metronome {
    pthread_t thread;
    _Atomic bool stop;
    sw_channel *commands, *beats;
};

static void play_block(void) {
    nanosleep(&(struct timespec){ .tv_nsec = 1000000000L / RATE * BLOCK },
              NULL);
}

/* The local variables are its state: nobody else sees them. */
static void *engine(void *data) {
    struct metronome *m = data;
    struct command c;
    struct beat beat = { 0 };
    int tempo = TEMPO;
    long next = 0;

    for (long frame = 0; !m->stop; frame += BLOCK) {
        while (sw_channel_receive(m->commands, &c))
            tempo = c.tempo;
        if (frame >= next) {
            next = frame + RATE * 60L / tempo;
            beat.number++;
            beat.frame = frame;
            sw_channel_send(m->beats, &beat); /* if full, the window is late */
        }
        play_block();
    }
    return NULL;
}

/* ---- 2. The wrapper, on the app's thread ----
 *
 * The app only uses these functions, and never looks inside the struct. */

static struct metronome *metronome_start(void) {
    struct metronome *m = calloc(1, sizeof *m);

    if (!m)
        return NULL;
    m->commands = sw_channel_new(struct command, 16);
    m->beats = sw_channel_new(struct beat, 64);
    if (!m->commands || !m->beats ||
        pthread_create(&m->thread, NULL, engine, m) != 0) {
        /* It couldn't start, so nobody will call metronome_stop. */
        sw_channel_free(m->commands);
        sw_channel_free(m->beats);
        free(m);
        return NULL;
    }
    return m;
}

/* Posts a message. False if there is no room for it. */
static bool metronome_set_tempo(struct metronome *m, int tempo) {
    return sw_channel_send(m->commands, &(struct command){ tempo });
}

/* For the app to listen to. */
static sw_channel *metronome_beats(struct metronome *m) {
    return m->beats;
}

static void metronome_stop(struct metronome *m) {
    m->stop = true;
    pthread_join(m->thread, NULL);
    sw_channel_free(m->commands);
    sw_channel_free(m->beats);
    free(m);
}

/* ---- 3. The app ---- */

struct app {
    struct metronome *metronome;
    int tempo;
    struct beat last;
};

static bool heard(sw_io *io, void *state, const void *message) {
    struct app *a = state;
    (void)io;
    a->last = *(const struct beat *)message;
    return true; /* draw again */
}

/* Once, when the window opens. */
static void start(sw_io *io, void *state) {
    struct app *a = state;
    sw_io_drain(io, metronome_beats(a->metronome), 16, heard);
}

static void draw(sw_ui *ui, void *state) {
    struct app *a = state;
    char text[64];
    int tempo = a->tempo;

    snprintf(text, sizeof text, "Beat %d at %.2f s", a->last.number,
             (double)a->last.frame / RATE);
    sw_label(ui, text, sw_s.text.xl);
    if (sw_stepper(ui, &tempo, 40, 240, 10) &&
        metronome_set_tempo(a->metronome, tempo))
        a->tempo = tempo;
}

int main(void) {
    struct app app = { .metronome = metronome_start(), .tempo = TEMPO };

    if (!app.metronome)
        return 1;
    int status = sw_run(&(sw_app){
        .name = "metronome",
        .width = 300,
        .height = 100,
        .state = &app,
        .draw = draw,
        .start = start,
    });
    metronome_stop(app.metronome);
    return status;
}
