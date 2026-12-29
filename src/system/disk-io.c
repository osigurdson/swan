#define _GNU_SOURCE
#include "rates.h"

bool swansys_read_disk_io(struct swansys_disk_io *io, const char *device) {
    char path[sizeof SWAN_BLOCK_ROOT + sizeof io->sample.name + 6];
    bool ok = false;
    if (*device && strlen(device) < sizeof io->sample.name &&
        !strchr(device, '/') && strcmp(device, ".") && strcmp(device, "..")) {
        snprintf(path, sizeof path, SWAN_BLOCK_ROOT "/%s/stat", device);
        FILE *f = fopen(path, "r");
        if (f) {
            /* Block statistics count 512-byte sectors regardless of device
             * geometry. */
            unsigned long long reads, writes;
            if (fscanf(f, "%*s %*s %llu %*s %*s %*s %llu", &reads, &writes) ==
                2)
                ok = sys_rates(&io->sample, device, reads * 512, writes * 512,
                               &io->read_bytes_per_second,
                               &io->write_bytes_per_second, &io->ready);
            fclose(f);
        }
    }
    if (!ok)
        *io = (struct swansys_disk_io){ 0 };
    return ok;
}
