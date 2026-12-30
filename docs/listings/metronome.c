/* A metronome that keeps time on a thread of its own. It makes no sound: a
 * pause stands in for the sound card. */
#define _POSIX_C_SOURCE 200809L
#include "swan.h"
#include <pthread.h>
#include <stdio.h>
#include <time.h>

enum { RATE = 48000, BLOCK = 256 }; /* a block is about 5 ms of sound */

struct command {
    int tempo; /* beats a minute, or 0 to stop */
};
struct beat {
    int number;
    long frame; /* when it was, by the sound card's clock */
};
struct metronome {
    sw_channel *commands, *beats;
    pthread_t thread;
    int tempo;
    struct beat last;
};

static void play_block(void) {
    nanosleep(&(struct timespec){ .tv_nsec = 1000000000L / RATE * BLOCK },
              NULL);
}

static void *engine(void *data) {
    struct metronome *m = data;
    struct command c = { .tempo = 120 };
    struct beat beat = { 0 };
    long next = 0;

    for (long frame = 0;; frame += BLOCK) {
        while (sw_channel_receive(m->commands, &c)) {
            if (!c.tempo)
                return NULL;
        }
        if (frame >= next) {
            next = frame + RATE * 60L / c.tempo;
            beat.number++;
            beat.frame = frame;
            sw_channel_send(m->beats, &beat); /* if full, the window is late */
        }
        play_block();
    }
}

static bool heard(sw_io *io, void *data, const void *message) {
    struct metronome *m = data;
    (void)io;
    m->last = *(const struct beat *)message;
    return true;
}

static void start(sw_io *io, void *data) {
    struct metronome *m = data;
    sw_io_drain(io, m->beats, 16, heard);
}

static void draw(sw_ui *ui, void *data) {
    struct metronome *m = data;
    char text[64];
    int tempo = m->tempo;

    snprintf(text, sizeof text, "Beat %d at %.2f s", m->last.number,
             (double)m->last.frame / RATE);
    sw_label(ui, text, sw_s.text.xl);
    sw_stepper(ui, &tempo, 40, 240, 10);
    if (tempo != m->tempo &&
        sw_channel_send(m->commands, &(struct command){ tempo }))
        m->tempo = tempo;
}

int main(void) {
    struct metronome m = {
        .commands = sw_channel_new(struct command, 16),
        .beats = sw_channel_new(struct beat, 64),
        .tempo = 120,
    };
    if (!m.commands || !m.beats ||
        pthread_create(&m.thread, NULL, engine, &m) != 0)
        return 1;
    int status = sw_run(&(sw_app){
        .name = "metronome",
        .width = 300,
        .height = 100,
        .state = &m,
        .draw = draw,
        .start = start,
    });
    /* The window is gone. Stop the thread before freeing what it uses. */
    while (!sw_channel_send(m.commands, &(struct command){ 0 }))
        play_block();
    pthread_join(m.thread, NULL);
    sw_channel_free(m.commands);
    sw_channel_free(m.beats);
    return status;
}
