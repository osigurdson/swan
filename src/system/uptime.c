#include "swan-system.h"
#include <sys/sysinfo.h>

bool swansys_read_uptime(struct swansys_uptime *uptime) {
    struct sysinfo info;
    if (sysinfo(&info))
        return false;
    uptime->seconds = info.uptime;
    uptime->cores = get_nprocs();
    for (int i = 0; i < 3; i++)
        uptime->load[i] = info.loads[i] / (double)(1 << SI_LOAD_SHIFT);
    return true;
}
