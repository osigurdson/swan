#include "backlight.h"

bool swansys_read_brightness(float *percent) {
    struct sys_backlight b;
    if (!sys_find_backlight(&b))
        return false;
    *percent = 100.0f * (float)b.now / (float)b.max;
    return true;
}
