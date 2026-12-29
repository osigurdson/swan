#ifndef FAKE_LIBS_H
#define FAKE_LIBS_H
#include "../src/system/pulse.h"
#include <stdbool.h>

/* What fake-libs.c answers, and what it was asked. */
struct fake {
    bool up;                /* is there a sound server? */
    struct pulse_sink sink; /* its only output, if it has a name */
    bool locked, timer_set;
    int contexts, contexts_freed;

    bool no_bus;
    int bus_lost; /* the next writes that fail */
    int bus_opened;
    char call[256];
};
extern struct fake fake;
void fake_up(bool up);
void fake_retry(void);     /* the time for the timer has come */
void fake_event(int type); /* 0 for an output, or anything else */
#endif
