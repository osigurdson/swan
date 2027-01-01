/* make fuzz: SVG files, as picture.c there. */
#include "picture.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    enum { W = 40, H = 31 };
    static uint32_t out[W * H];
    struct picture_source source = { .data = data, .size = size, .fd = -1 };
    struct picture_info info;
    unsigned lacks;

    if (sw__picture_info(&source, &info))
        return 0;
    if (!info.svg)
        return -1;
    if (!(info.width > 0 && info.width <= PICTURE_MOST_SIDE + 1 &&
          info.height > 0 && info.height <= PICTURE_MOST_SIDE + 1))
        __builtin_trap();
    /* Without its left side, as where a picture is cut off. */
    struct picture_part part = { info.width * 0.1f, 0, info.width * 0.9f,
                                 info.height };
    sw__picture_draw(&source, &info, part, out, W, H, &lacks);
    return 0;
}
