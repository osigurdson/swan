/* stb implementations for the tests only; libswan doesn't use them. Built
 * without warnings, since this is third-party code. */
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
