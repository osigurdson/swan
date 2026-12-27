#include "canvas.h"
#include <math.h>
#include <stddef.h>
#include <string.h>

static uint32_t premultiply(uint32_t argb, unsigned coverage)
{
	unsigned a = ((argb >> 24) * coverage + 127) / 255;
	unsigned r = (((argb >> 16) & 0xff) * a + 127) / 255;
	unsigned g = (((argb >> 8) & 0xff) * a + 127) / 255;
	unsigned b = ((argb & 0xff) * a + 127) / 255;

	return a << 24 | r << 16 | g << 8 | b;
}

/* Source-over: src is premultiplied. Two channels at a time, without a branch,
 * so that a see-through fill is vectorized. For every v here, v / 255 is
 * (v + 1 + (v >> 8)) >> 8. */
static uint32_t over(uint32_t src, uint32_t dst)
{
	const uint32_t two = 0xff00ff;
	uint32_t keep = 255 - (src >> 24);
	uint32_t rb = (dst & two) * keep + 0x7f007f;
	uint32_t ag = (dst >> 8 & two) * keep + 0x7f007f;

	rb = (rb + 0x10001 + (rb >> 8 & two)) >> 8 & two;
	ag = (ag + 0x10001 + (ag >> 8 & two)) & ~two;
	return src + (rb | ag);
}

/* Premultiplied, so all four channels fade alike. */
static uint32_t fade(uint32_t argb, float keep)
{
	uint32_t out = 0;

	for (int shift = 0; shift < 32; shift += 8)
		out |= (uint32_t)((float)((argb >> shift) & 0xff) * keep + 0.5f)
		       << shift;
	return out;
}

struct rect canvas_bounds(const struct canvas *canvas, struct rect r)
{
	int x0 = r.x < 0 ? 0 : r.x;
	int y0 = r.y < 0 ? 0 : r.y;
	int x1 = r.x + r.w > canvas->width ? canvas->width : r.x + r.w;
	int y1 = r.y + r.h > canvas->height ? canvas->height : r.y + r.h;

	if (canvas->limited) {
		struct rect c = canvas->limit;
		x0 = x0 > c.x ? x0 : c.x;
		y0 = y0 > c.y ? y0 : c.y;
		x1 = x1 < c.x + c.w ? x1 : c.x + c.w;
		y1 = y1 < c.y + c.h ? y1 : c.y + c.h;
	}
	if (canvas->clipped) {
		struct rect c = canvas->clip;
		x0 = x0 > c.x ? x0 : c.x;
		y0 = y0 > c.y ? y0 : c.y;
		x1 = x1 < c.x + c.w ? x1 : c.x + c.w;
		y1 = y1 < c.y + c.h ? y1 : c.y + c.h;
	}

	return (struct rect){ x0, y0, x1 > x0 ? x1 - x0 : 0,
			      y1 > y0 ? y1 - y0 : 0 };
}

/* How much of pixel (x, y) is inside r with corners rounded to radius, from 0
 * to 1, using the signed distance from the pixel centre to the edge. */
static float rounded_coverage(struct rect r, float radius, int x, int y)
{
	float half_w = r.w / 2.0f, half_h = r.h / 2.0f;
	float max_radius = half_w < half_h ? half_w : half_h;

	if (radius > max_radius) {
		radius = max_radius;
	}
	if (radius < 0) {
		radius = 0;
	}

	float qx = fabsf(x + 0.5f - (r.x + half_w)) - (half_w - radius);
	float qy = fabsf(y + 0.5f - (r.y + half_h)) - (half_h - radius);
	float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
	float inside = qx > qy ? qx : qy;
	float d = sqrtf(ox * ox + oy * oy) + (inside < 0 ? inside : 0) - radius;
	float coverage = 0.5f - d;

	return coverage <= 0 ? 0 : coverage >= 1 ? 1 : coverage;
}

static float clip_coverage(const struct canvas *canvas, int x, int y)
{
	/* A square clip covers every pixel it is asked about: callers only
	 * reach pixels inside its rectangle. Skip the corner maths then. */
	if (!canvas->clipped || canvas->clip_radius <= 0) {
		return 1;
	}
	return rounded_coverage(canvas->clip, canvas->clip_radius, x, y);
}

/* Blend argb over pixel (x, y) at coverage 0..1, inside the clip. */
void canvas_blend(struct canvas *canvas, int x, int y, uint32_t argb,
		  float coverage)
{
	coverage *= clip_coverage(canvas, x, y);
	if (coverage <= 0) {
		return;
	}

	uint32_t *pixel = canvas->pixels + (size_t)y * canvas->width + x;
	unsigned alpha = coverage >= 1 ? 255 :
					 (unsigned)(coverage * 255 + 0.5f);
	*pixel = over(premultiply(argb, alpha), *pixel);
}

/* Pixels within half a thickness of the line are inside. */
void canvas_line(struct canvas *canvas, float x1, float y1, float x2, float y2,
		 float thickness, uint32_t argb)
{
	float half = thickness / 2, dx = x2 - x1, dy = y2 - y1;
	float length2 = dx * dx + dy * dy;
	int left = (int)floorf(fminf(x1, x2) - half - 1);
	int top = (int)floorf(fminf(y1, y2) - half - 1);
	int right = (int)ceilf(fmaxf(x1, x2) + half + 1);
	int bottom = (int)ceilf(fmaxf(y1, y2) + half + 1);
	struct rect r = canvas_bounds(
		canvas, (struct rect){ left, top, right - left, bottom - top });

	for (int y = r.y; y < r.y + r.h; y++) {
		for (int x = r.x; x < r.x + r.w; x++) {
			float px = x + 0.5f - x1, py = y + 0.5f - y1;
			float t = length2 > 0 ? (px * dx + py * dy) / length2 :
						0;
			t = fminf(fmaxf(t, 0), 1);
			float d = hypotf(px - t * dx, py - t * dy);
			canvas_blend(canvas, x, y, argb,
				     fminf(half + 0.5f - d, 1));
		}
	}
}

void canvas_arc(struct canvas *canvas, struct rect r, float thickness,
		float from, float to, uint32_t argb)
{
	const float turn = 6.28318531f;
	float half = thickness / 2;
	float radius = (float)(r.w < r.h ? r.w : r.h) / 2 - half;
	float cx = r.x + r.w / 2.0f, cy = r.y + r.h / 2.0f;
	bool whole = to - from >= 1;
	struct rect b = canvas_bounds(canvas, r);

	if (radius <= 0 || !(to > from))
		return;
	float ax = radius * sinf(from * turn), ay = -radius * cosf(from * turn);
	float bx = radius * sinf(to * turn), by = -radius * cosf(to * turn);
	for (int y = b.y; y < b.y + b.h; y++) {
		for (int x = b.x; x < b.x + b.w; x++) {
			float px = x + 0.5f - cx, py = y + 0.5f - cy;
			float d = fabsf(hypotf(px, py) - radius);
			if (d >= half + 0.5f)
				continue;
			if (!whole) {
				float at = atan2f(px, -py) / turn - from;
				/* Past its ends, the distance to the nearer. */
				if (at - floorf(at) > to - from)
					d = fminf(hypotf(px - ax, py - ay),
						  hypotf(px - bx, py - by));
			}
			canvas_blend(canvas, x, y, argb,
				     fminf(half + 0.5f - d, 1));
		}
	}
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
	if (canvas->limited) {
		struct rect r = canvas->limit;
		for (int y = r.y; y < r.y + r.h; y++) {
			uint32_t *row =
				canvas->pixels + (size_t)y * canvas->width;
			for (int x = r.x; x < r.x + r.w; x++)
				row[x] = pixel;
		}
		return;
	}
	size_t count = (size_t)canvas->width * canvas->height;

	for (size_t i = 0; i < count; i++) {
		canvas->pixels[i] = pixel;
	}
}

/* Keep solid runs simple enough for the compiler to vectorize. */
static void fill_run(struct canvas *canvas, int y, int start, int end,
		     uint32_t argb, uint32_t src)
{
	uint32_t *row = canvas->pixels + (size_t)y * canvas->width;
	if (canvas->clipped) {
		for (int x = start; x < end; x++) {
			canvas_blend(canvas, x, y, argb, 1);
		}
	} else if ((src >> 24) == 255) {
		for (int x = start; x < end; x++) {
			row[x] = src;
		}
	} else {
		for (int x = start; x < end; x++) {
			row[x] = over(src, row[x]);
		}
	}
}

/* Clip once per image. Opaque pixels already have their final representation. */
void canvas_blit(struct canvas *canvas, struct rect r, const uint32_t *pixels)
{
	struct rect area = canvas_bounds(canvas, r);
	if (!area.w || !area.h)
		return;
	for (int y = area.y; y < area.y + area.h; y++) {
		const uint32_t *src =
			pixels + (size_t)(y - r.y) * r.w + (area.x - r.x);
		uint32_t *dst =
			canvas->pixels + (size_t)y * canvas->width + area.x;
		if (canvas->clipped && canvas->clip_radius > 0) {
			for (int x = 0; x < area.w; x++)
				canvas_blend(canvas, area.x + x, y, src[x], 1);
			continue;
		}
		for (int x = 0; x < area.w; x++) {
			uint32_t color = src[x];
			dst[x] = (color >> 24) == 255 ?
					 color :
					 over(premultiply(color, 255), dst[x]);
		}
	}
}

void canvas_fill(struct canvas *canvas, struct rect r, uint32_t argb)
{
	uint32_t src = premultiply(argb, 255);

	r = canvas_bounds(canvas, r);
	for (int y = r.y; y < r.y + r.h; y++) {
		fill_run(canvas, y, r.x, r.x + r.w, argb, src);
	}
}

void canvas_erase(struct canvas *canvas, struct rect r, float radius)
{
	struct rect c = canvas_bounds(canvas, r);
	int corner =
		(int)ceilf(fminf(radius, (float)(r.w < r.h ? r.w : r.h) / 2));
	if (corner < 0)
		corner = 0;

	for (int y = c.y; y < c.y + c.h; y++) {
		uint32_t *row = canvas->pixels + (size_t)y * canvas->width;
		bool band = y < r.y + corner || y >= r.y + r.h - corner;
		int left = band && c.x < r.x + corner ? r.x + corner : c.x;
		int end = c.x + c.w, right = end;
		if (band && right > r.x + r.w - corner)
			right = r.x + r.w - corner;
		if (left < right)
			memset(row + left, 0,
			       (size_t)(right - left) * sizeof *row);
		for (int x = c.x; band && x < end; x++) {
			if (x >= left && x < right)
				continue;
			row[x] = fade(row[x],
				      1 - rounded_coverage(r, radius, x, y));
		}
	}
}

void canvas_fill_rounded(struct canvas *canvas, struct rect r, float radius,
			 uint32_t argb)
{
	float half_w = r.w / 2.0f, half_h = r.h / 2.0f;
	float max_radius = half_w < half_h ? half_w : half_h;

	if (radius > max_radius) {
		radius = max_radius;
	}
	if (radius <= 0) {
		canvas_fill(canvas, r, argb);
		return;
	}

	/* Only the corner squares, corner x corner pixels, are partly
	 * covered; everything else is a plain fill. Skipping the distance
	 * maths there makes big rounded panels cheap. */
	int corner = (int)ceilf(radius);
	uint32_t src = premultiply(argb, 255);
	struct rect c = canvas_bounds(canvas, r);
	for (int y = c.y; y < c.y + c.h; y++) {
		bool band = y < r.y + corner || y >= r.y + r.h - corner;
		int x = c.x, end = c.x + c.w;
		int right = band ? r.x + r.w - corner : end;
		if (right > end) {
			right = end;
		}
		for (; band && x < end && x < r.x + corner; x++) {
			canvas_blend(canvas, x, y, argb,
				     rounded_coverage(r, radius, x, y));
		}
		if (x < right) {
			fill_run(canvas, y, x, right, argb, src);
			x = right;
		}
		for (; x < end; x++) {
			canvas_blend(canvas, x, y, argb,
				     rounded_coverage(r, radius, x, y));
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

static bool in_word(uint32_t c, bool digits)
{
	return c >= 0x80 || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
	       (digits && c >= '0' && c <= '9');
}

int canvas_next_column(uint32_t c, int column, int tab)
{
	return c == '\t' && tab ? (column / tab + 1) * tab : column + 1;
}

struct text_line canvas_next_line(const struct tiny_font *font,
				  const char **text, int room, int tab)
{
	int advance = tiny_font_metrics(font).advance;
	const char *p = *text, *resume = NULL; /* where to go on from a break */
	struct text_line line = { .start = p }, broken = { 0 };
	uint32_t before = ' ', c;

	for (;; before = c) {
		const char *at = p;
		c = utf8_next(&p);
		if (!c || c == '\n') {
			line.end = at;
			*text = c && (*p || tab) ? p : NULL;
			return line;
		}
		if (c == ' ' || (tab && c == '\t')) {
			if (before != ' ' && before != '\t') {
				broken = line;
				broken.end = at;
			}
			if (broken.end)
				resume = p;
			line.width = canvas_next_column(c, line.width / advance,
							tab) *
				     advance;
			continue;
		}
		if (line.width + advance > room && broken.end) {
			*text = resume;
			return broken;
		}
		if (line.width + advance > room && tab && line.width) {
			line.end = *text = at;
			return line;
		}
		line.width += advance;
		const char *after = p;
		if (c == '-' && in_word(before, true) &&
		    in_word(utf8_next(&after), false)) {
			broken = line;
			broken.end = resume = p;
		}
	}
}

void canvas_text(struct canvas *canvas, struct tiny_font *font, int x, int y,
		 const char *text, uint32_t argb)
{
	int advance = tiny_font_metrics(font).advance;
	uint32_t cp;
	struct rect area = canvas_bounds(
		canvas, (struct rect){ 0, 0, canvas->width, canvas->height });

	while ((cp = utf8_next(&text))) {
		const struct tiny_glyph *glyph = tiny_font_glyph(font, cp);
		if (glyph) {
			int left = x + glyph->left;
			int top = y - glyph->top;
			for (int gy = 0; gy < glyph->height; gy++) {
				int py = top + gy;
				if (py < area.y || py >= area.y + area.h) {
					continue;
				}
				const uint8_t *alpha =
					glyph->alpha +
					(size_t)gy * glyph->width;
				for (int gx = 0; gx < glyph->width; gx++) {
					int px = left + gx;
					if (px < area.x ||
					    px >= area.x + area.w ||
					    !alpha[gx]) {
						continue;
					}
					canvas_blend(canvas, px, py, argb,
						     alpha[gx] / 255.0f);
				}
			}
		}
		x += advance;
	}
}
