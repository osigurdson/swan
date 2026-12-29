#include "swan-system.h"
#include <stdio.h>

bool swansys_read_temperature(float *celsius, const char *path) {
    FILE *f = fopen(path, "r");
    if (!f)
        return false;
    int milli;
    char extra;
    bool ok = fscanf(f, "%d %c", &milli, &extra) == 1;
    fclose(f);
    if (ok)
        *celsius = milli / 1000.0f;
    return ok;
}
