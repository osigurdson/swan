/* What the generated shader code needs from shader-runtime.c. */
#ifndef SWAN_SHADER_RUNTIME_H
#define SWAN_SHADER_RUNTIME_H

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include "swan.h"
#include <stddef.h>

struct shader_program;
struct shader_code {
    const void *words; /* SPIR-V */
    size_t bytes;
    const char *name;
    size_t data_bytes;              /* of the struct main takes, or 0 */
    uint32_t particles, stride;     /* for SW_SHADER_PARTICLES */
    bool moves;                     /* it uses f.time */
    struct shader_program *program; /* the runtime's, once drawn */
};

void sw__draw_shader(sw_ui *ui, struct shader_code *code, float seconds,
                     uint32_t steps, const void *data, size_t bytes,
                     const sw_style *styles, int count);

/* swan_code_NAME is a string, so it has a zero after it. */
#define SW__DEFINE_SHADER(id, size, count_, stride_, moves_)                   \
    void sw_shader_##id##_draw(sw_ui *ui, float seconds, uint32_t steps,       \
                               const void *data, size_t bytes,                 \
                               const sw_style *styles, int count) {            \
        static struct shader_code code = {                                     \
            .words = swan_code_##id,                                           \
            .bytes = sizeof swan_code_##id - 1,                                \
            .name = #id,                                                       \
            .data_bytes = size,                                                \
            .particles = count_,                                               \
            .stride = stride_,                                                 \
            .moves = moves_,                                                   \
        };                                                                     \
        sw__draw_shader(ui, &code, seconds, steps, data, bytes, styles,        \
                        count);                                                \
    }

/* The runtime is slow to compile, so builds that keep its object file define
 * this. Otherwise it is part of the generated code. */
#ifndef SWAN_SHADER_RUNTIME_OBJECT
#include "shader-runtime.c"
#endif
#endif
