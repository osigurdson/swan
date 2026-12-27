/* Headless first frame. PNG with one stored deflate block per scanline,
 * so we only need one row of scratch space and no compression library. */
#define _GNU_SOURCE
#include "ui.h"
#include "io.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void png_u32(unsigned char *out, uint32_t v)
{
	for (int i = 0; i < 4; i++)
		out[i] = (unsigned char)(v >> (24 - i * 8));
}

static bool png_chunk(FILE *f, const char *tag, const unsigned char *data,
		      size_t len)
{
	unsigned char header[8], tail[4];
	png_u32(header, (uint32_t)len);
	memcpy(header + 4, tag, 4);
	uint32_t crc = UINT32_MAX;
	for (size_t i = 0; i < len + 4; i++) {
		crc ^= i < 4 ? header[4 + i] : data[i - 4];
		for (int bit = 0; bit < 8; bit++)
			crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0);
	}
	png_u32(tail, ~crc);
	return fwrite(header, 1, 8, f) == 8 &&
	       (!len || fwrite(data, 1, len, f) == len) &&
	       fwrite(tail, 1, 4, f) == 4;
}

static bool shot_png(FILE *f, const uint32_t *pixels, int w, int h,
		     unsigned char *row)
{
	unsigned char header[13] = { [8] = 8, [9] = 2 }; /* 8-bit RGB */
	png_u32(header, w);
	png_u32(header + 4, h);
	const unsigned char zlib[] = { 0x78, 0x01 };
	if (fwrite("\211PNG\r\n\032\n", 1, 8, f) != 8 ||
	    !png_chunk(f, "IHDR", header, sizeof header) ||
	    !png_chunk(f, "IDAT", zlib, sizeof zlib))
		return false;

	unsigned len = 1 + 3 * w;
	row[1] = len;
	row[2] = len >> 8;
	row[3] = ~row[1];
	row[4] = ~row[2];
	row[5] = 0; /* filter: none */
	uint32_t a = 1, b = 0;
	for (int y = 0; y < h; y++) {
		row[0] = y == h - 1; /* BFINAL */
		for (int x = 0; x < w; x++) {
			uint32_t rgb = *pixels++;
			row[6 + 3 * x] = rgb >> 16;
			row[7 + 3 * x] = rgb >> 8;
			row[8 + 3 * x] = rgb;
		}
		/* Adler-32 includes the filter byte, not the block header. */
		for (unsigned i = 5; i < len + 5; i++) {
			a = (a + row[i]) % 65521;
			b = (b + a) % 65521;
		}
		if (!png_chunk(f, "IDAT", row, len + 5))
			return false;
	}
	unsigned char sum[4];
	png_u32(sum, (b << 16) | a);
	return png_chunk(f, "IDAT", sum, sizeof sum) &&
	       png_chunk(f, "IEND", NULL, 0);
}

static int shot_option(const char *name, int max)
{
	const char *s = getenv(name);
	if (!s || !*s)
		return 1;
	char *end;
	long n = strtol(s, &end, 10);
	if (*end || n < 1 || n > max) {
		fprintf(stderr, "swan: %s must be an integer from 1 to %d\n",
			name, max);
		return 0;
	}
	return (int)n;
}

bool sw__shot(sw_ui *ui, struct io_loop *loop, const char *path)
{
	int scale = shot_option("SWAN_SHOT_SCALE", 8);
	int ticks = shot_option("SWAN_SHOT_TICKS", 10000);
	if (!scale || !ticks)
		return false;
	const sw_app *app = ui->app;
	for (int i = 0; i < ticks; i++)
		io_tick(loop);

	const char *text = getenv("SWAN_SHOT_TIME");
	if (text && *text) {
		char *end;
		double seconds = strtod(text, &end);
		if (*end || !(seconds >= 0 && seconds <= 3600)) {
			fprintf(stderr,
				"swan: SWAN_SHOT_TIME must be from 0 to 3600 seconds\n");
			return false;
		}
		ui->time = (float)seconds;
		int rate = app->steps_per_second ? app->steps_per_second : 60;
		for (int i = 0; app->step && i < (int)(seconds * rate + 0.5); i++)
			if (!app->step(app->state))
				break;
	}

	ui_set_scale(ui, 120 * scale);
	sw__fit(ui);
	if (ui->width > 16384 / scale || ui->height > 16384 / scale) {
		fprintf(stderr,
			"swan: screenshot exceeds 16384 pixels per side\n");
		return false;
	}
	int w = ui->width * scale, h = ui->height * scale;
	uint32_t *pixels = malloc((size_t)w * h * sizeof *pixels);
	unsigned char *row = malloc(6 + 3 * w);
	bool ok = false;
	if (pixels && row) {
		ui_render_settled(ui, pixels, w, h, NULL);
		FILE *f = fopen(path, "wb");
		if (f) {
			ok = shot_png(f, pixels, w, h, row);
			if (fclose(f) != 0)
				ok = false;
		}
	}
	if (!ok)
		fprintf(stderr, "swan: cannot write %s: %s\n", path,
			strerror(errno));
	free(row);
	free(pixels);
	return ok;
}
