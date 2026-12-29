#include "dots.h"
#include "swan.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* Each display column spans its samples' minimum and maximum. */
static void paint_columns(const sw_canvas *canvas, const void *data,
                          size_t bytes, bool dotted) {
    const float *pairs = data;
    int buckets = (int)(bytes / (2 * sizeof *pairs));
    /* A Braille-like grid in physical pixels. Keep an odd row count
     * so silence always lands on a dot, even in very small drawings. */
    int width = canvas->width;
    int mid = (canvas->height - DOT_SIZE) / (2 * DOT_PITCH);
    int center = (canvas->height - DOT_SIZE) / 2;
    int left = 0;
    uint32_t baseline = (canvas->content & 0xffffff) | 0x33000000;
    if (dotted) {
        width = dot_count(canvas->width);
        left = dot_offset(canvas->width, width);
        for (int x = 0; x < width; x++) {
            sw_canvas_fill(
                canvas,
                (sw_rect){ left + x * DOT_PITCH, center, DOT_SIZE, DOT_SIZE },
                baseline);
        }
    } else {
        sw_canvas_fill(canvas, (sw_rect){ 0, canvas->height / 2, width, 1 },
                       baseline);
    }
    if (!buckets) {
        return;
    }
    float prev_lo = 0, prev_hi = 0;
    bool have_prev = false;
    for (int x = 0; x < width; x++) {
        int b0 = (int)((long long)buckets * x / width);
        int b1 = (int)((long long)buckets * (x + 1) / width);
        b1 = b1 > b0 ? b1 : b0 + 1;
        float lo = 1, hi = -1;
        for (int b = b0; b < b1 && b < buckets; b++) {
            lo = pairs[b * 2] < lo ? pairs[b * 2] : lo;
            hi = pairs[b * 2 + 1] > hi ? pairs[b * 2 + 1] : hi;
        }
        if (hi < lo) {
            continue; /* no samples here */
        }
        /* Reach the previous column, so sparse samples draw a line. */
        float column_lo = lo, column_hi = hi;
        if (have_prev) {
            lo = prev_hi < lo ? prev_hi : lo;
            hi = prev_lo > hi ? prev_lo : hi;
        }
        prev_lo = column_lo;
        prev_hi = column_hi;
        have_prev = true;
        if (!dotted) {
            float half = canvas->height / 2.0f;
            int top = (int)(half - hi * half + 0.5f);
            int bottom = (int)(half - lo * half + 0.5f);
            /* A sample at -1 belongs on the last row, inside the canvas. */
            if (top == canvas->height) {
                top--;
            }
            sw_canvas_fill(
                canvas,
                (sw_rect){ x, top, 1, bottom - top > 1 ? bottom - top : 1 },
                canvas->color);
            continue;
        }
        int top = (int)((1 - hi) * mid + 0.5f);
        int bottom = (int)((1 - lo) * mid + 0.5f);
        for (int row = top; row <= bottom; row++) {
            int y = center + (row - mid) * DOT_PITCH;
            sw_canvas_fill(
                canvas,
                (sw_rect){ left + x * DOT_PITCH, y, DOT_SIZE, DOT_SIZE },
                canvas->color);
        }
    }
}

static void paint_waveform(const sw_canvas *canvas, const void *data,
                           size_t bytes) {
    paint_columns(canvas, data, bytes, false);
}

static void paint_dotted(const sw_canvas *canvas, const void *data,
                         size_t bytes) {
    paint_columns(canvas, data, bytes, true);
}

/* Waveforms keep at most this many min/max pairs, however long the audio:
 * more than a column each at 2x on a wide window, and 16 KB to copy. */
enum { WAVE_BUCKETS = 2048 };

void swc_waveform_with(sw_ui *ui, const float *samples, int count,
                       const sw_style *styles, int style_count) {
    if (count < 0 || (count && !samples)) {
        fputs("swc_waveform: pass an array and its length\n", stderr);
        abort();
    }
    bool dotted = has_style(styles, style_count, SW__DOTTED);
    bool filled = has_style(styles, style_count, SW__FILLED);
    float pairs[2 * WAVE_BUCKETS];
    int buckets = count < WAVE_BUCKETS ? count : WAVE_BUCKETS;

    for (int b = 0; b < buckets; b++) {
        int from = (int)((long long)count * b / buckets);
        int to = (int)((long long)count * (b + 1) / buckets);
        float pair[2] = { 1, -1 };
        for (int i = from; i < to; i++) {
            float v = isfinite(samples[i]) ? samples[i] : 0;
            v = v < -1 ? -1 : v > 1 ? 1 : v;
            pair[0] = v < pair[0] ? v : pair[0];
            pair[1] = v > pair[1] ? v : pair[1];
        }
        if (filled) {
            float peak = -pair[0] > pair[1] ? -pair[0] : pair[1];
            pair[0] = -peak;
            pair[1] = peak;
        }
        pairs[2 * b] = pair[0];
        pairs[2 * b + 1] = pair[1];
    }
    sw_drawing drawing = { 160, 48, dotted ? paint_dotted : paint_waveform,
                           pairs, (size_t)buckets * 2 * sizeof *pairs };
    sw_custom_with(ui, &drawing, styles, style_count);
}
