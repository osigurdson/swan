#include "counters.h"
#include <string.h>

bool sw_sys_read_cpu(struct sw_sys_cpu *cpu) {
    FILE *f = fopen(SWAN_PROC_ROOT "/stat", "r");
    char line[512];
    bool ok = f && fgets(line, sizeof line, f) && !strncmp(line, "cpu ", 4) &&
              sys_counters(cpu, line + 4);
    if (f)
        fclose(f);
    if (!ok)
        *cpu = (struct sw_sys_cpu){ 0 };
    return ok;
}
