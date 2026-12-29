#include "paths.h"
#include "swan-system.h"
#include <net/route.h>
#include <stdio.h>

/* Kernels list a route that refuses packets too, as lo or *. */
static bool sys_usable(unsigned flags) {
    return flags & RTF_UP && !(flags & RTF_REJECT);
}

bool swansys_default_interface(char *name, size_t size) {
    char line[512], device[64], best[64] = "";
    unsigned flags, metric, lowest = 0;
    unsigned long to, mask;
    FILE *f = fopen(SWAN_PROC_ROOT "/net/route", "r");
    while (f && fgets(line, sizeof line, f)) {
        if (sscanf(line, "%63s %lx %*x %x %*d %*d %u %lx", device, &to, &flags,
                   &metric, &mask) == 5 &&
            !to && !mask && sys_usable(flags) &&
            (!best[0] || metric < lowest)) {
            lowest = metric;
            snprintf(best, sizeof best, "%s", device);
        }
    }
    if (f)
        fclose(f);
    /* A network with only IPv6 has its default route here. */
    f = best[0] ? NULL : fopen(SWAN_PROC_ROOT "/net/ipv6_route", "r");
    while (f && fgets(line, sizeof line, f)) {
        if (sscanf(line,
                   "00000000000000000000000000000000 00 %*s %*s %*s %x %*x %*x "
                   "%x %63s",
                   &metric, &flags, device) == 3 &&
            sys_usable(flags) && (!best[0] || metric < lowest)) {
            lowest = metric;
            snprintf(best, sizeof best, "%s", device);
        }
    }
    if (f)
        fclose(f);
    int len = snprintf(name, size, "%s", best);
    return len > 0 && (size_t)len < size;
}
