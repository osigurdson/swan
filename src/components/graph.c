#include "dots.h"
#include "swan.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static float graph_percent(float value) {
    if (!isfinite(value) || value < 0)
        return 0;
    return value > 100 ? 100 : value;
}

static void paint_dotted_graph(const sw_canvas *canvas, const void *data,
                               size_t bytes) {
    const float *values = data;
    int count = (int)(bytes / sizeof *values);
    if (!count)
        return;
    int cols = dot_count(canvas->width), rows = dot_count(canvas->height);
    int left = dot_offset(canvas->width, cols),
        top = dot_offset(canvas->height, rows);
    for (int x = 0; x < cols; x++) {
        /* Repeat sparse samples, preserve brief peaks in dense histories. */
        int from = (long long)x * count / cols;
        int to = (long long)(x + 1) * count / cols;
        float peak = graph_percent(values[from]);
        for (int i = from + 1; i < to; i++) {
            float value = graph_percent(values[i]);
            if (value > peak)
                peak = value;
        }
        int level = (int)(peak * rows / 100 + 0.5f);
        if (peak > 0 && !level)
            level = 1;
        for (int y = 0; y < rows; y++) {
            sw_rect dot = { left + x * DOT_PITCH, top + y * DOT_PITCH, DOT_SIZE,
                            DOT_SIZE };
            sw_canvas_fill(canvas, dot,
                           y >= rows - level ? canvas->color : canvas->track);
        }
    }
}

static void paint_graph(const sw_canvas *canvas, const void *data,
                        size_t bytes) {
    const float *values = data;
    int count = (int)(bytes / sizeof *values);
    for (int i = 0; i < count; i++) {
        int x0 = (int)((long long)canvas->width * i / count);
        int x1 = (int)((long long)canvas->width * (i + 1) / count);
        float v = graph_percent(values[i]);
        int h = (int)(canvas->height * v / 100 + 0.5f);
        if (x1 - x0 >= 3) {
            x1--; /* Leave a gap when there's room. */
        }
        if (h < 1) {
            h = 1;
        }
        sw_canvas_fill(canvas, (sw_rect){ x0, canvas->height - h, x1 - x0, h },
                       canvas->color);
    }
}

void swc_graph_with(sw_ui *ui, const float *values, int count,
                    const sw_style *styles, int style_count) {
    if (count < 0 || (count && !values) ||
        (size_t)count > SIZE_MAX / sizeof *values) {
        fputs("swc_graph: pass an array and its length\n", stderr);
        abort();
    }
    sw_drawing drawing = { 160, 48, paint_graph, values,
                           (size_t)count * sizeof *values };
    if (has_style(styles, style_count, SW__DOTTED))
        drawing.paint = paint_dotted_graph;
    sw_custom_with(ui, &drawing, styles, style_count);
}
