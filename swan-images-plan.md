# swan: images plan

Status (2026-12-19): not started. This is the plan for showing pixel images in swan: app icons
first, then album art, avatars or a wallpaper thumbnail. The library plan is `swan-plan.md`.

## 1. Why now

The launcher in `~/dev/scratch/swantest/launcher.c` shows each app as a coloured tile with its
first letter, because swan has no way to draw an image. A launcher, a dock, a tray, a media
pill and a notification popup all want icons, and those are what swan is meant for.

What exists today:

- `swan_custom` gives a paint callback a canvas, but it can only paint with
  `swan_canvas_fill`, which fills rectangles. One 1x1 fill per pixel works, but it's a
  workaround. The app has to handle display scaling itself, and swan copies the pixel data
  into the frame arena on every frame.
- `third_party/stb/stb_image.h` is already in the repo, but only the headless tests use it.
- The canvas (`src/canvas.c`) is premultiplied ARGB8888 with a clip rect and rounded clips. It
  has no blit.

## 2. What icons look like on a real system

Measured on this machine (Arch, GNOME): about 65 of the launcher's apps have icons. About 26 of
them have a PNG at some size in hicolor or `/usr/share/pixmaps`. About 36 are SVG only
(`hicolor/scalable/apps`), and 2 are only in other themes such as Adwaita or breeze.
`hicolor/48x48/apps` holds only 18 files.

So **PNG alone covers less than half of the icons.** A launcher needs SVG too, or it falls back
to letter tiles for most apps. That decides where decoding goes (section 4).

## 3. The API

One new widget that takes pixels the app has already decoded:

```c
/* An image of w x h pixels, 0xAARRGGBB with straight alpha, row by row.
 * Shown at w x h logical pixels unless sized with SWAN_W / SWAN_H, scaled to
 * fit. SWAN_ROUNDED clips the corners. Swan keeps a copy keyed by the
 * pixels pointer and version, so pass the same pointer each frame and bump
 * version when the pixels change. */
#define swan_image(...) SWAN__CALL3(swan_image_with, ...)
struct swan_pixels {
	const uint32_t *argb;
	int width, height;
	uint32_t version;
};
void swan_image_with(struct swan_ui *ui, const struct swan_pixels *image,
		     const struct swan_style *styles, int count);
```

Decisions:

- **Swan takes pixels, not file names.** Decoding PNG, SVG or JPEG is the app's job. Apps that
  show no images don't grow, and the library stays free of file formats. Swan can ship small
  helpers later (section 5) without changing this call.
- **Straight alpha in, premultiplied inside.** Apps get straight alpha from stb_image and
  nanosvg. Swan premultiplies once when it copies the pixels, not on every frame.
- **Don't copy the pixels every frame.** A 48x48 icon is 9 KB, and a launcher shows about 7. Swan
  keeps one converted copy per `(argb, version)` in the UI, and frees copies that weren't
  used last frame, like widget identity does.
- **Scaling.** Images are scaled to their box in buffer pixels: bilinear when shrinking by up to
  2x, box filter beyond that. An app that cares about sharpness at 2x passes a 96 px source for
  a 48 px box. A `SWAN_W(12)` image at scale 1.5 draws into 72 buffer pixels.
- **Clips work as they do for fills.** `SWAN_ROUNDED(n)` gives rounded icon corners using the
  existing antialiased clip. `swan_clip_begin` applies to images too.
- **Caching.** `SWAN_CACHE` rows hold images like any other paint. A changed version or pointer
  damages the image's rect.

## 4. Decoding stays in the app

Both decoders are single headers that the app compiles in only if it uses them:

| Format | Library | Notes |
| --- | --- | --- |
| PNG | `stb_image.h`, already in `third_party/` | `#define STBI_ONLY_PNG` keeps it small |
| SVG | nanosvg (`nanosvg.h` + `nanosvgrast.h`, zlib licence) | Handles most app icons. No text and no filters, which icons rarely use |

To check before committing to it: the added size of each one in a stripped release build.
Release apps are meant to be about 75 KB (the launcher is already 132 KB), and an icon decoder
should cost tens of KB, not hundreds.

## 5. Icon lookup (a helper, later)

Finding an icon from a `.desktop` file's `Icon=` value is the same job in every launcher, dock and
tray, so it may earn a helper in `components/`, outside the core:

```c
/* Decode the best icon named name (or an absolute path) for size logical pixels at the
 * current scale. Returns false if no PNG or SVG was found; fall back to something else. */
bool swan_icon_load(const char *name, int size, struct swan_pixels *out);
void swan_icon_free(struct swan_pixels *icon);
```

Lookup order, following the icon theme spec in a simplified form:

1. An absolute path is used as it is.
2. The user's theme, if it can be read cheaply (`gtk-3.0/settings.ini`, otherwise skip), then
   `hicolor`. Search `~/.local/share/icons` and each `$XDG_DATA_DIRS/icons`.
3. Within a theme, prefer an exact PNG size of at least size x scale, then `scalable` SVG, then
   the nearest larger PNG, then the nearest smaller one.
4. `/usr/share/pixmaps`.

Load icons in `poll` or at startup, never in `draw`. For a launcher, decode lazily: only the
icons on screen, cached by app.

Whether this ships in swan or stays in the launcher is decided after the launcher uses it. A
second app (a dock or a tray) has to want it first.

## 6. Steps

1. `canvas_blit` in `src/canvas.c`: scaled, premultiplied, clipped, limited to damage. Unit
   tests next to the canvas tests, with a golden image of a scaled, rounded icon at 1x and 1.5x.
2. `swan_image` in `ui.c` with the per-image copy cache, and the export check (`make check`).
3. Use it in the launcher: stb_image for PNG only, with letter tiles as the fallback. Measure
   the binary size.
4. Add nanosvg to the launcher. Measure again, and count how many apps still fall back.
5. Decide on the `components/` icon helper (section 5), then update `swan-plan.md` and
   `swan-limitations.md`.

## 7. Open questions

- Should images be able to tint (`SWAN_TEXT` recolouring a symbolic icon to the theme's
  content colour)? Symbolic icons (`hicolor/symbolic`, 48 here) would then follow the theme.
  It's cheap to add, but wait until a tray or panel needs it.
- Animated images (GIF, spinners): no. An app can swap versions on poll.
- Memory: is a cap needed on the copy cache, or is "drop what wasn't used last frame"
  enough? Check this against `memory-efficiency-plan.md`.
