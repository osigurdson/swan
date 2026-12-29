/* Compare a frame against tests/golden/NAME.png, or rewrite it when
 * SWAN_UPDATE_GOLDEN is set. The frame is also written to OUT_DIR, so a
 * failure can be looked at. */
#include "golden.h"
#include "stb_image.h"
#include "stb_image_write.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int golden(const uint32_t *pixels, int width, int height, const char *name,
           const char *golden_dir, const char *out_dir) {
    size_t bytes = (size_t)width * height * 4;
    int failed = 0;
    unsigned char *rgba = malloc(bytes);
    char golden_path[512], out_path[512];

    /* Premultiplied ARGB to RGBA; everything here is opaque. */
    for (size_t i = 0; i < (size_t)width * height; i++) {
        rgba[i * 4 + 0] = (unsigned char)(pixels[i] >> 16);
        rgba[i * 4 + 1] = (unsigned char)(pixels[i] >> 8);
        rgba[i * 4 + 2] = (unsigned char)pixels[i];
        rgba[i * 4 + 3] = (unsigned char)(pixels[i] >> 24);
    }
    snprintf(golden_path, sizeof golden_path, "%s/%s.png", golden_dir, name);
    snprintf(out_path, sizeof out_path, "%s/%s.png", out_dir, name);
    stbi_write_png(out_path, width, height, 4, rgba, width * 4);

    const char *update = getenv("SWAN_UPDATE_GOLDEN");
    if (update && *update) {
        stbi_write_png(golden_path, width, height, 4, rgba, width * 4);
        printf("wrote %s\n", golden_path);
        free(rgba);
        return 0;
    }
    int w, h, channels;
    unsigned char *expected = stbi_load(golden_path, &w, &h, &channels, 4);
    if (!expected) {
        fprintf(stderr, "%s: missing; run `make golden` to create it\n",
                golden_path);
        failed = 1;
    } else if (w != width || h != height) {
        fprintf(stderr, "%s: size %dx%d, expected %dx%d\n", golden_path, width,
                height, w, h);
        failed = 1;
    } else if (memcmp(expected, rgba, bytes) != 0) {
        fprintf(stderr,
                "%s: differs; see %s, and run `make golden` if the change is "
                "intended\n",
                golden_path, out_path);
        failed = 1;
    }
    stbi_image_free(expected);
    free(rgba);
    return failed;
}
