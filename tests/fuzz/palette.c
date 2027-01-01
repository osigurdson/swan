/* make fuzz: themes in files. One that can be read is the same after it was
 * saved and read again. */
#define _GNU_SOURCE
#include "../../src/core/palette.c"
#include <assert.h>
#include <sys/mman.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static char path[32];
    struct palette p;
    sw_theme theme, again;
    char why[160];

    if (size > PALETTE_MAX_BYTES || memchr(data, 0, size))
        return -1;
    if (!*path) {
        int fd = memfd_create("theme", 0);
        assert(fd >= 0);
        snprintf(path, sizeof path, "/proc/self/fd/%d", fd);
    }
    /* No longer than it has to be, so that reading past its end is noticed. */
    char *text = malloc(size + 1);
    memcpy(text, data, size);
    text[size] = 0;
    bool read = palette_parse(&p, text, why, sizeof why);
    free(text);
    if (!read)
        return 0;
    palette_map(&p, &theme);
    assert(sw_theme_save(&theme, path));
    assert(sw__palette_read(&again, path, why, sizeof why) == PALETTE_READ);
    assert(again.radius == theme.radius);
    assert(!memcmp(again.colors, theme.colors, sizeof theme.colors));
    return 0;
}
