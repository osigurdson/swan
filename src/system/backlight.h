#ifndef SWAN_BACKLIGHT_H
#define SWAN_BACKLIGHT_H
#include "paths.h"
#include "swan-system.h"
#include <dirent.h>
#include <stdio.h>
#include <string.h>

struct sys_backlight {
    char name[256];
    long now, max;
};

static long sys_backlight_number(const char *name, const char *file) {
    char path[512];
    long value = -1;
    snprintf(path, sizeof path, SWAN_BACKLIGHT_ROOT "/%s/%s", name, file);
    FILE *f = fopen(path, "r");
    if (!f)
        return -1;
    if (fscanf(f, "%ld", &value) != 1)
        value = -1;
    fclose(f);
    return value;
}

/* The first by name, so that reading and setting use the same one. */
static bool sys_find_backlight(struct sys_backlight *b) {
    *b = (struct sys_backlight){ .max = -1 };
    DIR *dir = opendir(SWAN_BACKLIGHT_ROOT);
    struct dirent *entry;
    while (dir && (entry = readdir(dir))) {
        if (entry->d_name[0] != '.' &&
            (!b->name[0] || strcmp(entry->d_name, b->name) < 0))
            strcpy(b->name, entry->d_name);
    }
    if (dir)
        closedir(dir);
    if (b->name[0]) {
        b->now = sys_backlight_number(b->name, "brightness");
        b->max = sys_backlight_number(b->name, "max_brightness");
    }
    return b->max > 0 && b->now >= 0 && b->now <= b->max;
}
#endif
