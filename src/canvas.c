#include "canvas.h"
#include <stddef.h>

static uint32_t premultiply(uint32_t argb, unsigned coverage)
{
	unsigned a = ((argb >> 24) * coverage + 127) / 255;
	unsigned r = (((argb >> 16) & 0xff) * a + 127) / 255;
	unsigned g = (((argb >> 8) & 0xff) * a + 127) / 255;
	unsigned b = ((argb & 0xff) * a + 127) / 255;

	return a << 24 | r << 16 | g << 8 | b;
}

/* Source-over: src is premultiplied. */
static uint32_t over(uint32_t src, uint32_t dst)
{
	unsigned keep = 255 - (src >> 24);
	uint32_t out = 0;

	if (keep == 0) {
		return src;
	}
	for (int shift = 0; shift < 32; shift += 8) {
		unsigned s = (src >> shift) & 0xff;
		unsigned d = (dst >> shift) & 0xff;
		out |= (uint32_t)(s + (d * keep + 127) / 255) << shift;
	}
	return out;
}

static struct rect clip(const struct canvas *canvas, struct rect r)
{
	int x0 = r.x < 0 ? 0 : r.x;
	int y0 = r.y < 0 ? 0 : r.y;
	int x1 = r.x + r.w > canvas->width ? canvas->width : r.x + r.w;
	int y1 = r.y + r.h > canvas->height ? canvas->height : r.y + r.h;

	return (struct rect){ x0, y0, x1 > x0 ? x1 - x0 : 0,
			      y1 > y0 ? y1 - y0 : 0 };
}

int scale_length(int logical, unsigned scale120)
{
	int64_t scaled = (int64_t)logical * scale120;

	/* Round half away from zero, the same way for negative positions. */
	return (int)(scaled >= 0 ? (scaled + 60) / 120 :
				   -((-scaled + 60) / 120));
}

struct rect scale_rect(struct rect r, unsigned scale120)
{
	int x0 = scale_length(r.x, scale120);
	int y0 = scale_length(r.y, scale120);

	return (struct rect){ x0, y0, scale_length(r.x + r.w, scale120) - x0,
			      scale_length(r.y + r.h, scale120) - y0 };
}

void canvas_clear(struct canvas *canvas, uint32_t argb)
{
	uint32_t pixel = premultiply(argb, 255);
	size_t count = (size_t)canvas->width * canvas->height;

	for (size_t i = 0; i < count; i++) {
		canvas->pixels[i] = pixel;
	}
}

void canvas_fill(struct canvas *canvas, struct rect r, uint32_t argb)
{
	uint32_t src = premultiply(argb, 255);

	r = clip(canvas, r);
	for (int y = r.y; y < r.y + r.h; y++) {
		uint32_t *row = canvas->pixels + (size_t)y * canvas->width;
		for (int x = r.x; x < r.x + r.w; x++) {
			row[x] = over(src, row[x]);
		}
	}
}

void canvas_outline(struct canvas *canvas, struct rect r, int thickness,
		    uint32_t argb)
{
	int t = thickness;

	if (t < 1) {
		t = 1;
	}
	if (2 * t >= r.w || 2 * t >= r.h) {
		canvas_fill(canvas, r, argb);
		return;
	}
	canvas_fill(canvas, (struct rect){ r.x, r.y, r.w, t }, argb);
	canvas_fill(canvas, (struct rect){ r.x, r.y + r.h - t, r.w, t }, argb);
	canvas_fill(canvas, (struct rect){ r.x, r.y + t, t, r.h - 2 * t },
		    argb);
	canvas_fill(canvas,
		    (struct rect){ r.x + r.w - t, r.y + t, t, r.h - 2 * t },
		    argb);
}

uint32_t utf8_next(const char **text)
{
	const unsigned char *s = (const unsigned char *)*text;
	uint32_t cp;
	int extra;

	if (s[0] == 0) {
		return 0;
	}
	if (s[0] < 0x80) {
		*text += 1;
		return s[0];
	}
	if (s[0] >= 0xc2 && s[0] <= 0xdf) {
		cp = s[0] & 0x1f;
		extra = 1;
	} else if (s[0] >= 0xe0 && s[0] <= 0xef) {
		cp = s[0] & 0x0f;
		extra = 2;
	} else if (s[0] >= 0xf0 && s[0] <= 0xf4) {
		cp = s[0] & 0x07;
		extra = 3;
	} else {
		*text += 1;
		return 0xfffd;
	}
	for (int i = 1; i <= extra; i++) {
		if ((s[i] & 0xc0) != 0x80) {
			*text += 1;
			return 0xfffd;
		}
		cp = cp << 6 | (s[i] & 0x3f);
	}
	/* Reject overlong forms, surrogates and values past U+10FFFF. */
	if ((extra == 2 && cp < 0x800) || (extra == 3 && cp < 0x10000) ||
	    (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff) {
		*text += 1;
		return 0xfffd;
	}
	*text += 1 + extra;
	return cp;
}

int canvas_text_width(const struct tiny_font *font, const char *text)
{
	int advance = tiny_font_metrics(font).advance;
	int width = 0;

	/* The built-in font is monospace: every character is one advance. */
	while (utf8_next(&text)) {
		width += advance;
	}
	return width;
}

void canvas_text(struct canvas *canvas, struct tiny_font *font, int x, int y,
		 const char *text, uint32_t argb)
{
	int advance = tiny_font_metrics(font).advance;
	uint32_t cp;

	while ((cp = utf8_next(&text))) {
		const struct tiny_glyph *glyph = tiny_font_glyph(font, cp);
		if (glyph) {
			int left = x + glyph->left;
			int top = y - glyph->top;
			for (int gy = 0; gy < glyph->height; gy++) {
				int py = top + gy;
				if (py < 0 || py >= canvas->height) {
					continue;
				}
				uint32_t *row = canvas->pixels +
						(size_t)py * canvas->width;
				const uint8_t *alpha =
					glyph->alpha +
					(size_t)gy * glyph->width;
				for (int gx = 0; gx < glyph->width; gx++) {
					int px = left + gx;
					if (px < 0 || px >= canvas->width ||
					    !alpha[gx]) {
						continue;
					}
					row[px] = over(premultiply(argb,
								   alpha[gx]),
						       row[px]);
				}
			}
		}
		x += advance;
	}
}
