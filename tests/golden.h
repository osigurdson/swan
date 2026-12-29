#ifndef SWAN_TEST_GOLDEN_H
#define SWAN_TEST_GOLDEN_H

#include <stdint.h>

/* pixels is width x height opaque ARGB. Returns 1 if it differs from the
 * golden image (and says why), 0 if it matches or was rewritten. */
int golden(const uint32_t *pixels, int width, int height, const char *name,
           const char *golden_dir, const char *out_dir);

#endif
