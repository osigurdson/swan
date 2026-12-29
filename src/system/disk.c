#include "swan-system.h"
#include <sys/statvfs.h>

bool swansys_read_disk(struct swansys_disk *disk, const char *path) {
    struct statvfs fs;
    if (statvfs(path, &fs) || !fs.f_blocks || fs.f_bfree > fs.f_blocks)
        return false;
    unsigned long long unit = fs.f_frsize;
    unsigned long long used = (fs.f_blocks - fs.f_bfree) * unit;
    unsigned long long available =
        fs.f_bavail <= fs.f_bfree ? fs.f_bavail * unit : 0;
    *disk = (struct swansys_disk){ fs.f_blocks * unit, used, available,
                                   used + available
                                       ? 100.0 * used / (used + available)
                                       : 0 };
    return true;
}
