/* make fuzz: PNG and JPEG files. None may crash, or read or write where it
 * shouldn't. */
#include "picture.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    enum { W = 32, H = 20 };
    static uint32_t out[W * H];
    struct picture_source source = { .data = data, .size = size, .fd = -1 };
    struct picture_info info;
    unsigned lacks;

    if (sw__picture_info(&source, &info))
        return 0;
    /* SVGs have a program of their own, and large pictures only take long. */
    if (info.svg || info.width * info.height > 400000)
        return -1;
    struct picture_part part = { 0, 0, info.width, info.height };
    sw__picture_draw(&source, &info, part, out, W, H, &lacks);
    return 0;
}
