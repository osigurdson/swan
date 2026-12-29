#ifndef SWAN_RATES_H
#define SWAN_RATES_H
#include "paths.h"
#include "swan-system.h"
#include <stdio.h>
#include <string.h>

static bool sys_rates(struct swansys_io_sample *sample, const char *name,
                      unsigned long long in, unsigned long long out,
                      double *in_rate, double *out_rate, bool *ready) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now))
        return false;
    double elapsed = difftime(now.tv_sec, sample->time.tv_sec) +
                     (now.tv_nsec - sample->time.tv_nsec) / 1e9;
    *ready = elapsed > 0 && !strcmp(name, sample->name) &&
             in >= sample->in_bytes && out >= sample->out_bytes;
    *in_rate = *ready ? (in - sample->in_bytes) / elapsed : 0;
    *out_rate = *ready ? (out - sample->out_bytes) / elapsed : 0;
    memmove(sample->name, name, strlen(name) + 1);
    sample->time = now;
    sample->in_bytes = in;
    sample->out_bytes = out;
    return true;
}
#endif
