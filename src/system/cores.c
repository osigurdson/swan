#include "counters.h"
#include <string.h>

size_t sw_sys_read_cores(struct sw_sys_cpu *cores, size_t capacity) {
    FILE *f = fopen(SWAN_PROC_ROOT "/stat", "r");
    char line[512];
    size_t next = 0;
    if (f) {
        while (fgets(line, sizeof line, f)) {
            if (strncmp(line, "cpu", 3))
                break;
            if (line[3] == ' ')
                continue;
            unsigned id;
            int pos;
            if (sscanf(line + 3, "%u %n", &id, &pos) != 1 || id < next)
                break;
            while (next < id && next < capacity)
                cores[next++] = (struct sw_sys_cpu){ 0 };
            if (id < capacity && !sys_counters(&cores[id], line + 3 + pos))
                cores[id] = (struct sw_sys_cpu){ 0 };
            next = (size_t)id + 1;
        }
        fclose(f);
    }
    for (size_t i = next; i < capacity; i++)
        cores[i] = (struct sw_sys_cpu){ 0 };
    return next;
}
