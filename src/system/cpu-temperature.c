#include "paths.h"
#include "swan-system.h"
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

bool swansys_find_cpu_temperature(char *path, size_t size) {
    /* The best first. acpitz is often near the CPU, but not always. */
    static const char *const chips[] = { "coretemp", "k10temp", "zenpower",
                                         "cpu_thermal", "acpitz" };
    enum { CHIPS = sizeof chips / sizeof *chips };
    size_t best = CHIPS;
    char found[512] = "", file[512], chip[64];
    DIR *dir = opendir(SWAN_HWMON_ROOT);
    struct dirent *entry;
    while (dir && (entry = readdir(dir))) {
        if (entry->d_name[0] == '.')
            continue;
        snprintf(file, sizeof file, SWAN_HWMON_ROOT "/%s/name", entry->d_name);
        FILE *f = fopen(file, "r");
        if (!f)
            continue;
        if (fscanf(f, "%63s", chip) != 1)
            chip[0] = 0;
        fclose(f);
        size_t i = 0;
        while (i < best && strcmp(chip, chips[i]))
            i++;
        /* 1 is the whole chip. Old Intel ones only have cores, from 2. */
        for (int n = 1; n <= 2 && i < best; n++) {
            snprintf(file, sizeof file, SWAN_HWMON_ROOT "/%s/temp%d_input",
                     entry->d_name, n);
            if (!access(file, R_OK)) {
                best = i;
                strcpy(found, file);
            }
        }
    }
    if (dir)
        closedir(dir);
    int len = snprintf(path, size, "%s", found);
    return len > 0 && (size_t)len < size;
}
