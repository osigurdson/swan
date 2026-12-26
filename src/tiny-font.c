/* Copied from mib's src/tiny-font.c. Changes for swan: the font data is passed
 * to tiny_font_open instead of being compiled in (so an app can bring its own
 * font later), it is a smaller format, TVF2, which tools/subset-font.py describes,
 * and allocation uses calloc and free. */
#include "tiny-font.h"
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

/* Deliberately fixed bounds: no per-glyph malloc, growing arrays, or font VM. */
#define CACHE_SLOTS 256
#define CACHE_BYTES (48 * 1024)
#define MAX_EDGES 2048
#define MAX_DIMENSION 256
#define SAMPLES 8
#define MAX_COMMANDS 1024
#define RECORD_BYTES 8
#define HEADER_BYTES 24

struct edge {
	float x0, y0, x1, y1;
};
struct crossing {
	float x;
	int direction;
};
struct workspace {
	struct edge edges[MAX_EDGES];
	struct crossing crossings[MAX_EDGES];
	unsigned count;
};
struct entry {
	uint32_t codepoint, pixels64;
	struct tiny_glyph glyph;
};
struct tiny_font {
	const unsigned char *data; /* TVF2, checked by tiny_font_open */
	size_t size;
	unsigned pixels64, count, used;
	struct workspace *workspace;
	struct entry entries[CACHE_SLOTS];
	uint8_t cache[CACHE_BYTES];
};

static unsigned u16(const unsigned char *p)
{
	return p[0] | (unsigned)p[1] << 8;
}
static int s16(const unsigned char *p)
{
	unsigned n = u16(p);
	return n < 32768 ? (int)n : (int)n - 65536;
}
static uint32_t u32(const unsigned char *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
	       (uint32_t)p[3] << 24;
}
static int floor_int(float value)
{
	int n = (int)value;
	return n - (value < n);
}
static int ceil_int(float value)
{
	int n = (int)value;
	return n + (value > n);
}
static float absolute(float value)
{
	return value < 0 ? -value : value;
}

enum command { MOVE, LINE, CURVE, CLOSE, DONE, BAD };

/* Reads an outline, one command at a time. */
struct outline {
	const unsigned char *commands, *points, *end;
	unsigned at, count;
	int x, y; /* the last point */
	int control_x, control_y; /* of a CURVE */
};

static bool varint(const unsigned char **p, const unsigned char *end,
		   uint32_t *value)
{
	*value = 0;
	for (int shift = 0; shift < 21; shift += 7) {
		if (*p == end)
			return false;
		unsigned byte = *(*p)++;
		*value |= (uint32_t)(byte & 127) << shift;
		if (byte < 128)
			return true;
	}
	return false;
}

static bool open_outline(struct outline *o, const unsigned char *p,
			 const unsigned char *end)
{
	uint32_t count;
	*o = (struct outline){ .end = end };
	if (!varint(&p, end, &count) || count > MAX_COMMANDS ||
	    (count + 3) / 4 > (size_t)(end - p))
		return false;
	o->count = count;
	o->commands = p;
	o->points = p + (count + 3) / 4;
	return true;
}

static bool next_point(struct outline *o)
{
	uint32_t x, y;
	if (!varint(&o->points, o->end, &x) || !varint(&o->points, o->end, &y))
		return false;
	o->x += x & 1 ? -(int)(x >> 1) - 1 : (int)(x >> 1);
	o->y += y & 1 ? -(int)(y >> 1) - 1 : (int)(y >> 1);
	return o->x >= -32768 && o->x <= 32767 && o->y >= -32768 &&
	       o->y <= 32767;
}

static enum command next_command(struct outline *o)
{
	if (o->at == o->count)
		return DONE;
	enum command c = o->commands[o->at / 4] >> o->at % 4 * 2 & 3;
	o->at++;
	if (c == CLOSE)
		return c;
	if (!next_point(o))
		return BAD;
	if (c == CURVE) {
		o->control_x = o->x;
		o->control_y = o->y;
		if (!next_point(o))
			return BAD;
	}
	return c;
}

/* The font is generated, but check every record and outline before trusting it. */
static bool valid_font(const unsigned char *data, size_t size)
{
	if (size < HEADER_BYTES || memcmp(data, "TVF2", 4) || !u16(data + 4) ||
	    !u16(data + 6) || s16(data + 8) <= s16(data + 10) ||
	    !u16(data + 14) || u32(data + 16) != size || u32(data + 20))
		return false;
	unsigned count = u16(data + 14);
	size_t outlines = HEADER_BYTES + (size_t)count * RECORD_BYTES;
	if (outlines > size)
		return false;
	const unsigned char *p = data + outlines, *end = data + size;
	uint32_t previous = 0;
	for (unsigned i = 0; i < count; ++i) {
		const unsigned char *record =
			data + HEADER_BYTES + i * RECORD_BYTES;
		uint32_t cp = u32(record);
		struct outline o;
		/* One follows another, with nothing between them. */
		if (cp <= previous || cp > 0x10ffff ||
		    (cp >= 0xd800 && cp <= 0xdfff) ||
		    u32(record + 4) != (size_t)(p - data) - outlines ||
		    !open_outline(&o, p, end))
			return false;
		previous = cp;
		bool open = false;
		for (enum command c; (c = next_command(&o)) != DONE;) {
			/* A contour starts, goes on and is closed. */
			if (c == BAD || open == (c == MOVE))
				return false;
			open = c != CLOSE;
		}
		if (open)
			return false;
		p = o.points;
	}
	return p == end;
}

struct tiny_font *tiny_font_open(const unsigned char *data, size_t size)
{
	if (!data || !valid_font(data, size))
		return NULL;
	struct tiny_font *font = calloc(1, sizeof(struct tiny_font));
	if (font) {
		font->data = data;
		font->size = size;
	}
	return font;
}

void tiny_font_end_frame(struct tiny_font *font)
{
	if (font && font->workspace) {
		free(font->workspace);
		font->workspace = NULL;
	}
}

void tiny_font_close(struct tiny_font *font)
{
	if (!font)
		return;
	tiny_font_end_frame(font);
	free(font);
}

bool tiny_font_set_size(struct tiny_font *font, unsigned pixels64)
{
	if (!font || pixels64 < 64 || pixels64 > 128 * 64)
		return false;
	font->pixels64 = pixels64;
	return true;
}

struct tiny_font_metrics tiny_font_metrics_at(const struct tiny_font *font,
					      unsigned pixels64)
{
	const unsigned char *font_data = font->data;
	float scale = (float)pixels64 / (64 * u16(font_data + 4));
	struct tiny_font_metrics metrics = {
		.advance = (int)(u16(font_data + 6) * scale + 0.5f),
		.ascender = ceil_int(s16(font_data + 8) * scale),
		.descender = floor_int(s16(font_data + 10) * scale),
		.line_height =
			ceil_int((s16(font_data + 8) - s16(font_data + 10) +
				  s16(font_data + 12)) *
				 scale),
	};
	if (metrics.advance < 1)
		metrics.advance = 1;
	if (metrics.line_height < 1)
		metrics.line_height = 1;
	return metrics;
}

struct tiny_font_metrics tiny_font_metrics(const struct tiny_font *font)
{
	return tiny_font_metrics_at(font, font->pixels64);
}

static const unsigned char *lookup(const unsigned char *font_data, uint32_t cp)
{
	unsigned low = 0, high = u16(font_data + 14);
	while (low < high) {
		unsigned middle = low + (high - low) / 2;
		const unsigned char *record =
			font_data + HEADER_BYTES + middle * RECORD_BYTES;
		uint32_t value = u32(record);
		if (cp == value)
			return record;
		if (cp < value)
			high = middle;
		else
			low = middle + 1;
	}
	return NULL;
}

static bool edge(struct workspace *work, float x0, float y0, float x1, float y1)
{
	if (y0 == y1)
		return true;
	if (work->count == MAX_EDGES)
		return false;
	work->edges[work->count++] = (struct edge){ x0, y0, x1, y1 };
	return true;
}

static bool quadratic(struct workspace *work, float x0, float y0, float cx,
		      float cy, float x1, float y1, unsigned depth)
{
	/* Midpoint deviation <= 1/8 physical pixel, with an explicit depth bound. */
	if (depth == 10 || (absolute(x0 - 2 * cx + x1) <= 0.5f &&
			    absolute(y0 - 2 * cy + y1) <= 0.5f))
		return edge(work, x0, y0, x1, y1);
	float ax = (x0 + cx) / 2, ay = (y0 + cy) / 2;
	float bx = (cx + x1) / 2, by = (cy + y1) / 2;
	float mx = (ax + bx) / 2, my = (ay + by) / 2;
	return quadratic(work, x0, y0, ax, ay, mx, my, depth + 1) &&
	       quadratic(work, mx, my, bx, by, x1, y1, depth + 1);
}

/* The outline of a record in a checked font. */
static struct outline outline_of(const struct tiny_font *font,
				 const unsigned char *record)
{
	size_t outlines =
		HEADER_BYTES + (size_t)u16(font->data + 14) * RECORD_BYTES;
	struct outline o;
	open_outline(&o, font->data + outlines + u32(record + 4),
		     font->data + font->size);
	return o;
}

struct box {
	int left, bottom, right, top;
};

static void include(struct box *b, int x, int y)
{
	b->left = x < b->left ? x : b->left;
	b->right = x > b->right ? x : b->right;
	b->bottom = y < b->bottom ? y : b->bottom;
	b->top = y > b->top ? y : b->top;
}

/* Around every point, so also around the curves. */
static struct box bounds_of(struct outline o)
{
	struct box b = { 32767, 32767, -32768, -32768 };
	for (enum command c; (c = next_command(&o)) != DONE;) {
		if (c == CURVE)
			include(&b, o.control_x, o.control_y);
		if (c != CLOSE)
			include(&b, o.x, o.y);
	}
	return o.count ? b : (struct box){ 0 };
}

static bool flatten(struct outline o, struct workspace *work, float scale,
		    int left, int top)
{
	float x = 0, y = 0, start_x = 0, start_y = 0;
	work->count = 0;
	for (enum command c; (c = next_command(&o)) != DONE;) {
		if (c == CLOSE) {
			if (!edge(work, x, y, start_x, start_y))
				return false;
			x = start_x;
			y = start_y;
			continue;
		}
		float px = o.x * scale - left, py = top - o.y * scale;
		if (c == MOVE) {
			start_x = px;
			start_y = py;
		} else if (c == LINE) {
			if (!edge(work, x, y, px, py))
				return false;
		} else if (!quadratic(work, x, y, o.control_x * scale - left,
				      top - o.control_y * scale, px, py, 0)) {
			return false;
		}
		x = px;
		y = py;
	}
	return true;
}

static void span(uint8_t *row, int width, float x0, float x1)
{
	int begin = ceil_int(x0 * SAMPLES - 0.5f),
	    end = ceil_int(x1 * SAMPLES - 0.5f);
	if (begin < 0)
		begin = 0;
	if (end > width * SAMPLES)
		end = width * SAMPLES;
	while (begin < end) {
		int pixel = begin / SAMPLES;
		int next = (pixel + 1) * SAMPLES;
		if (next > end)
			next = end;
		row[pixel] += (uint8_t)(next - begin);
		begin = next;
	}
}

static void rasterize(struct workspace *work, uint8_t *alpha, int width,
		      int height)
{
	memset(alpha, 0, (size_t)width * height);
	for (int row = 0; row < height; ++row) {
		for (int sample = 0; sample < SAMPLES; ++sample) {
			float y = row + (sample + 0.5f) / SAMPLES;
			unsigned count = 0;
			for (unsigned i = 0; i < work->count; ++i) {
				struct edge e = work->edges[i];
				/* Half-open intervals avoid counting contour vertices twice. */
				if ((e.y0 <= y && y < e.y1) ||
				    (e.y1 <= y && y < e.y0)) {
					work->crossings[count++] =
						(struct crossing){
							e.x0 + (y - e.y0) *
									(e.x1 -
									 e.x0) /
									(e.y1 -
									 e.y0),
							e.y1 > e.y0 ? 1 : -1,
						};
				}
			}
			/* In-place sort: small crossing lists, no libc sorting allocations. */
			for (unsigned i = 1; i < count; ++i) {
				struct crossing value = work->crossings[i];
				unsigned at = i;
				while (at &&
				       work->crossings[at - 1].x > value.x) {
					work->crossings[at] =
						work->crossings[at - 1];
					--at;
				}
				work->crossings[at] = value;
			}
			int winding = 0;
			float start = 0;
			for (unsigned i = 0; i < count; ++i) {
				if (!winding)
					start = work->crossings[i].x;
				winding += work->crossings[i].direction;
				if (!winding)
					span(alpha + (size_t)row * width, width,
					     start, work->crossings[i].x);
			}
		}
	}
	for (int i = 0; i < width * height; ++i)
		alpha[i] = (uint8_t)((alpha[i] * 255u + SAMPLES * SAMPLES / 2) /
				     (SAMPLES * SAMPLES));
}

const struct tiny_glyph *tiny_font_glyph(struct tiny_font *font, uint32_t cp)
{
	if (!font || !font->pixels64)
		return NULL;
	const unsigned char *font_data = font->data;
	const unsigned char *record = lookup(font_data, cp);
	if (!record)
		record = lookup(font_data, 0xfffd);
	if (!record)
		return NULL;
	cp = u32(record);
	for (unsigned i = 0; i < font->count; ++i)
		if (font->entries[i].codepoint == cp &&
		    font->entries[i].pixels64 == font->pixels64)
			return &font->entries[i].glyph;
	float scale = (float)font->pixels64 / (64 * u16(font_data + 4));
	struct outline outline = outline_of(font, record);
	struct box box = bounds_of(outline);
	int left = floor_int(box.left * scale), top = ceil_int(box.top * scale);
	int width = ceil_int(box.right * scale) - left;
	int height = top - floor_int(box.bottom * scale);
	if (width < 0 || height < 0 || width > MAX_DIMENSION ||
	    height > MAX_DIMENSION)
		return NULL;
	unsigned bytes = (unsigned)(width * height);
	if (bytes > CACHE_BYTES)
		return NULL;
	if (font->count == CACHE_SLOTS || bytes > CACHE_BYTES - font->used)
		font->count = font->used =
			0; /* Simple bounded arena: flush, never grow. */
	uint8_t *alpha = font->cache + font->used;
	if (bytes) {
		if (!font->workspace) {
			void *p = calloc(1, sizeof(*font->workspace));
			if (!p)
				return NULL;
			font->workspace = p;
		}
		if (!flatten(outline, font->workspace, scale, left, top))
			return NULL;
		rasterize(font->workspace, alpha, width, height);
	}
	struct entry *entry = &font->entries[font->count++];
	*entry = (struct entry){ cp,
				 font->pixels64,
				 { width, height, left, top, alpha } };
	font->used += bytes;
	return &entry->glyph;
}
