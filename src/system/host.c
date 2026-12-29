#include "swan-system.h"
#include <stdio.h>
#include <sys/utsname.h>

bool sw_sys_read_host(struct sw_sys_host *host) {
    struct utsname info;
    if (uname(&info))
        return false;
    *host = (struct sw_sys_host){ 0 };
    snprintf(host->hostname, sizeof host->hostname, "%.255s", info.nodename);
    snprintf(host->kernel, sizeof host->kernel, "%.63s %.190s", info.sysname,
             info.release);
    return true;
}
