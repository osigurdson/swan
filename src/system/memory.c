#include "paths.h"
#include "swan-system.h"
#include <stdio.h>

bool swansys_read_memory(struct swansys_memory *memory) {
    FILE *f = fopen(SWAN_PROC_ROOT "/meminfo", "r");
    if (!f)
        return false;
    char line[256];
    struct swansys_memory m = { 0 };
    bool available = false;
    unsigned long long swap_free = 0;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, "MemTotal: %llu", &m.total_kib) == 1)
            continue;
        if (sscanf(line, "MemAvailable: %llu", &m.available_kib) == 1)
            available = true;
        if (sscanf(line, "SwapTotal: %llu", &m.swap_total_kib) == 1)
            continue;
        if (sscanf(line, "SwapFree: %llu", &swap_free) == 1 && available &&
            m.total_kib)
            break;
    }
    fclose(f);
    if (!available || !m.total_kib || m.available_kib > m.total_kib ||
        swap_free > m.swap_total_kib)
        return false;
    m.used_kib = m.total_kib - m.available_kib;
    m.swap_used_kib = m.swap_total_kib - swap_free;
    m.percent = 100.0 * m.used_kib / m.total_kib;
    *memory = m;
    return true;
}
