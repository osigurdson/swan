#include "paths.h"
#include "swan-system.h"
#include <stdio.h>
#include <string.h>

bool swansys_read_pss(struct swansys_process *p) {
    p->has_pss = false;
    p->pss_kib = 0;
    p->pss_age = 0;
    if (!p->pid[0] || strspn(p->pid, "0123456789") != strlen(p->pid))
        return false;
    char path[512], line[256];
    snprintf(path, sizeof path, SWAN_PROC_ROOT "/%s/smaps_rollup", p->pid);
    FILE *f = fopen(path, "r");
    if (!f)
        return false;
    bool found = false;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, "Pss: %lu", &p->pss_kib) == 1) {
            found = true;
            break;
        }
    }
    fclose(f);
    p->has_pss = found;
    return found;
}
