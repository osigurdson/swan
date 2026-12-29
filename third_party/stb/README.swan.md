stb_image 2.30 and stb_image_write, from https://github.com/nothings/stb.

`src/core/picture.c` compiles stb_image.h into libswan, for PNG and JPEG only.
The tests use both. Our one change is marked `swan:` in stb_image.h:

- `stbi__getn` returns at once for 0 bytes. An empty IDAT chunk gave memcpy a
  NULL pointer, which is undefined.

After an update, make the change again if it is still needed, and run broken
files through `sw__picture_draw` with ASan and UBSan.
