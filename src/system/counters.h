#ifndef SWAN_COUNTERS_H
#define SWAN_COUNTERS_H
#include "paths.h"
#include "swan-system.h"
#include <stdio.h>

static bool sys_counters(struct swansys_cpu *cpu, const char *line) {
    unsigned long long v[8] = { 0 };
    if (sscanf(line, "%llu %llu %llu %llu %llu %llu %llu %llu", &v[0], &v[1],
               &v[2], &v[3], &v[4], &v[5], &v[6], &v[7]) < 4)
        return false;
    /* Guest ticks already count towards user and nice. */
    unsigned long long busy = v[0] + v[1] + v[2] + v[5] + v[6] + v[7],
                       total = busy + v[3] + v[4];
    bool ready = cpu->total && total > cpu->total && busy >= cpu->busy &&
                 busy - cpu->busy <= total - cpu->total;
    float percent =
        ready ? 100.0 * (busy - cpu->busy) / (total - cpu->total) : 0;
    *cpu = (struct swansys_cpu){ percent, ready, busy, total };
    return true;
}
#endif
