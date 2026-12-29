#define _GNU_SOURCE
#include "rates.h"

bool swansys_read_network(struct swansys_network *network,
                          const char *interface_name) {
    FILE *f = fopen(SWAN_PROC_ROOT "/net/dev", "r");
    bool ok = false;
    if (f) {
        char line[1024], name[256];
        unsigned long long rx, tx;
        while (fgets(line, sizeof line, f)) {
            if (sscanf(line, " %255[^:]: %llu %*s %*s %*s %*s %*s %*s %*s %llu",
                       name, &rx, &tx) != 3 ||
                strcmp(name, interface_name))
                continue;
            ok = sys_rates(&network->sample, name, rx, tx,
                           &network->rx_bytes_per_second,
                           &network->tx_bytes_per_second, &network->ready);
            break;
        }
        fclose(f);
    }
    if (!ok)
        *network = (struct swansys_network){ 0 };
    return ok;
}
