/* Development-only host: keep the real Swan window and UI alive. */
#define _POSIX_C_SOURCE 200809L
#define SWAN_BACKDROP
#include "swan.h"
#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

/* Each module owns a live main() stack. Only one side runs app code at
 * a time. Dispatch callbacks on the same thread as startup and cleanup. */
struct hot_module {
    pthread_t thread;
    pthread_barrier_t handoff;
#ifdef SWAN_HOT_ARGS
    int (*entry)(int, char **);
    int argc;
    char **argv;
#else
    int (*entry)(void);
#endif
    enum { HOT_DRAW, HOT_START, HOT_CALL, HOT_STEP, HOT_STOP } command;
    sw_ui *ui;
    sw_io *io; /* cancels the module's events when it closes */
    void (*run)(void *arg);
    void *arg;
    bool changed;
    int status;
    void *handle;
    const sw_app *app;
};

struct hot_host {
    sw_app app;
    struct hot_module *current;
    const char *manifest;
    int argc;
    char **argv;
    char *seen;
    sw_io *io; /* set while the window runs */
};

static _Thread_local struct hot_module *running;

/* The CLI redirects sw_run in the module only. Returning from here lets
 * main release resources before the host joins its thread and unloads it. */
int sw_hot_run(const sw_app *app) {
    struct hot_module *m = running;
    if (!m || !app || m->app)
        return 1;
    m->app = app;
    for (;;) {
        pthread_barrier_wait(&m->handoff);
        pthread_barrier_wait(&m->handoff);
        switch (m->command) {
        case HOT_DRAW:
            app->draw(m->ui, app->state);
            break;
        case HOT_START:
            app->start(m->io, app->state);
            break;
        case HOT_CALL:
            m->run(m->arg);
            break;
        case HOT_STEP:
            m->changed = app->step(app->state);
            break;
        case HOT_STOP:
            return m->status;
        }
    }
}

static void *run_main(void *data) {
    struct hot_module *m = data;
    running = m;
#ifdef SWAN_HOT_ARGS
    /* getopt can reorder argv and applications can edit the strings. */
    optind = 0;
    m->status = m->entry(m->argc, m->argv);
#else
    m->status = m->entry();
#endif
    if (!m->app)
        pthread_barrier_wait(&m->handoff);
    return NULL;
}

static int hot_close(struct hot_module *m, int status) {
    if (!m)
        return status;
    /* While main's buffers are still there for sw_io_read. */
    if (m->io)
        sw_io_close(m->io);
    if (m->app) {
        m->status = status;
        m->command = HOT_STOP;
        pthread_barrier_wait(&m->handoff);
    }
    pthread_join(m->thread, NULL);
    status = m->status;
    pthread_barrier_destroy(&m->handoff);
    dlclose(m->handle);
    free(m);
    return status;
}

static struct hot_module *hot_open(const struct hot_host *h) {
    const char *path = h->seen;
    size_t size = sizeof(struct hot_module);
#ifdef SWAN_HOT_ARGS
    size += (h->argc + 1) * sizeof(char *);
    for (int i = 0; i < h->argc; ++i)
        size += strlen(h->argv[i]) + 1;
#endif
    struct hot_module *m = calloc(1, size);
    if (!m)
        return NULL;
#ifdef SWAN_HOT_ARGS
    m->argc = h->argc;
    m->argv = (char **)(m + 1);
    char *text = (char *)(m->argv + m->argc + 1);
    for (int i = 0; i < m->argc; ++i) {
        m->argv[i] = strcpy(text, h->argv[i]);
        text += strlen(text) + 1;
    }
#endif
    m->handle = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!m->handle) {
        fprintf(stderr, "swan: hot reload: %s\n", dlerror());
        goto fail;
    }
    void *symbol = dlsym(m->handle, "main");
    if (!symbol) {
        fprintf(stderr, "swan: hot reload: %s\n", dlerror());
        goto close;
    }
    _Static_assert(sizeof m->entry == sizeof symbol, "function pointer size");
    memcpy(&m->entry, &symbol, sizeof symbol);
    if (pthread_barrier_init(&m->handoff, NULL, 2))
        goto close;
    if (pthread_create(&m->thread, NULL, run_main, m)) {
        pthread_barrier_destroy(&m->handoff);
        goto close;
    }
    pthread_barrier_wait(&m->handoff);
    const sw_app *a = m->app;
    if (!a || !a->draw || a->width < 0 || a->height < 0 || a->max_fps < 0 ||
        a->max_width < 0 || a->max_height < 0 || a->steps_per_second < 0 ||
        (!a->step && a->steps_per_second) || a->custom_theme) {
        fprintf(stderr, "swan: hot reload: main returned early or app options "
                        "are unsupported\n");
        hot_close(m, 1);
        return NULL;
    }
    return m;

close:
    dlclose(m->handle);
fail:
    free(m);
    return NULL;
}

static bool same_string(const char *a, const char *b) {
    return (!a && !b) || (a && b && !strcmp(a, b));
}

/* The window keeps the options it opened with, so others need a new one. This
 * keeps the process id, which the watch script knows the app by. */
static void hot_restart(struct hot_host *h, struct hot_module *new) {
    const sw_app *a = new->app;
    const char *size = getenv("SWAN_SIZE_FILE");
    /* A size from the code wins over how large the window was before. */
    if (size && (h->app.width != a->width || h->app.height != a->height))
        remove(size);
    hot_close(new, 0);
    if (h->current->ui)
        sw_release_surfaces(h->current->ui);
    hot_close(h->current, 0);
    fflush(NULL);
    char **argv = h->argv - 2;
    execv(argv[0], argv);
    perror("swan: hot reload: restart watch");
    exit(1);
}

/* Release main from sw_hot_run, then wait for the callback to finish. */
static void dispatch(struct hot_module *m) {
    pthread_barrier_wait(&m->handoff);
    pthread_barrier_wait(&m->handoff);
}

/* Run a callback of the module on its own thread. */
static void call_module(void *data, void (*run)(void *arg), void *arg) {
    struct hot_module *m = data;
    m->run = run;
    m->arg = arg;
    m->command = HOT_CALL;
    dispatch(m);
}

static void start_module(struct hot_host *h) {
    struct hot_module *m = h->current;
    if (!h->io || !m)
        return;
    m->io = sw_io_open(h->io, m->app->state, call_module, m);
    if (!m->io || !m->app->start)
        return;
    m->command = HOT_START;
    dispatch(m);
}

static bool hot_update(struct hot_host *h) {
    FILE *file = fopen(h->manifest, "r");
    if (!file)
        return false;
    char *path = NULL;
    size_t capacity = 0;
    ssize_t len = getline(&path, &capacity, file);
    fclose(file);
    if (len <= 0) {
        free(path);
        return false;
    }
    if (path[len - 1] == '\n')
        path[len - 1] = 0;
    if (same_string(h->seen, path)) {
        free(path);
        return false;
    }
    free(h->seen);
    h->seen = path;
    if (*path == '!')
        return true;
    struct hot_module *new = hot_open(h);
    if (!new)
        return false;
    const sw_app *a = new->app;
    if (h->current &&
        (!same_string(h->app.name, a->name) ||
         !same_string(h->app.theme, a->theme) || h->app.width != a->width ||
         h->app.height != a->height || h->app.max_width != a->max_width ||
         h->app.max_height != a->max_height))
        hot_restart(h, new);
    if (h->current) {
        if (h->current->ui)
            sw_release_surfaces(h->current->ui);
        hot_close(h->current, 0);
    }
    h->current = new;
    h->app.max_fps = a->max_fps;
    /* Its list is on the module's stack, which lives as long as current. */
    h->app.style = a->style;
    h->app.steps_per_second = a->steps_per_second;
    start_module(h);
    return true;
}

/* Prefer word breaks, but split long identifiers on UTF-8 boundaries. */
static char *line_end(sw_ui *ui, char *start, int limit) {
    char *end = start, *space = NULL;
    int width = 0;
    while (*end) {
        char *next = end + 1;
        while (((unsigned char)*next & 0xc0) == 0x80)
            next++;
        char saved = *next;
        *next = 0;
        width += sw_text_width(ui, end);
        *next = saved;
        if (width > limit && end != start)
            return *end != ' ' && space ? space : end;
        if (*end == ' ' && end != start)
            space = end;
        end = next;
    }
    return end;
}

static void draw_error(sw_ui *ui, char *message) {
    sw_rect window = sw_window_rect(ui);
    if (!window.w || !window.h)
        return;
    uint32_t base = sw_argb(ui, sw_c.base_100);
    sw_color accent = sw_c.error;
    sw_fill_argb(ui, window, 0, (base & 0xffffff) | (180u << 24));

    /* Keep the file and line separate from the compiler's explanation. */
    char *separator = strstr(message, ": error: ");
    if (!separator)
        separator = strstr(message, ": fatal error: ");
    char *body = separator ? strstr(separator, "error: ") + 7 : message;
    int line = sw_text_height(ui);
    bool compact = window.w < 360 || window.h < 130;
    int pad = compact ? 4 : 18;
    int gap = compact ? 2 : 10;
    int width = compact ? window.w : window.w - 32;
    if (width > 560)
        width = 560;
    int text_width = width - 2 * pad - 4;
    int rows = 0;
    for (char *p = body; *p && rows * line < window.h; rows++) {
        p = line_end(ui, p, text_width);
        while (*p == ' ')
            p++;
    }
    /* In fitted windows use the spare leading before clipping a line. */
    if (compact && (rows + 1) * line + 2 * pad + gap > window.h) {
        int fit = (window.h - 2 * pad - gap) / (rows + 1);
        line = fit < 16 ? 16 : fit;
    }
    int height = 2 * pad + (rows + 1) * line + gap;
    if (height > window.h)
        height = window.h;
    int x = (window.w - width) / 2;
    int y = (window.h - height) / 2;
    sw_fill(ui, (sw_rect){ x, y, width, height }, compact ? 0 : 10,
            sw_c.base_200);
    sw_fill(ui,
            (sw_rect){ x, y + pad, 4, height > 2 * pad ? height - 2 * pad : 0 },
            2, accent);
    x += pad + 4;
    y += pad;
    if (separator)
        *separator = 0;
    const char *location = separator ? message : "Build error";
    if (sw_text_width(ui, location) > text_width && strrchr(location, '/'))
        location = strrchr(location, '/') + 1;
    sw_text(ui, x, y, location, accent);
    if (separator)
        *separator = ':';
    y += line + gap;
    while (*body && y < window.h) {
        char *end = line_end(ui, body, text_width);
        char saved = *end;
        *end = 0;
        sw_text(ui, x, y, body, sw_c.base_content);
        *end = saved;
        body = end;
        while (*body == ' ')
            body++;
        y += line;
    }
}

static void draw_module(sw_ui *ui, void *data) {
    struct hot_module *m = data;
    m->ui = ui;
    m->command = HOT_DRAW;
    sw_io *parent = sw_io_bind(ui, m->io);
    dispatch(m);
    sw_io_bind(ui, parent);
}

static void hot_draw(sw_ui *ui, void *data) {
    struct hot_host *h = data;
    if (*h->seen == '!') {
        if (h->current)
            sw_backdrop(ui, draw_module, h->current);
        draw_error(ui, h->seen + 1);
    } else if (h->current) {
        draw_module(ui, h->current);
    }
}

static bool hot_changed(sw_io *io, void *data) {
    (void)io;
    return hot_update(data);
}

static void hot_start(sw_io *io, void *data) {
    struct hot_host *h = data;
    h->io = io;
    if (!sw_io_watch(io, h->manifest, hot_changed))
        fprintf(stderr, "swan: hot reload: can't watch %s\n", h->manifest);
    start_module(h);
    /* A build can finish between main reading the manifest and the watch. */
    hot_update(h);
}

static bool hot_step(void *data) {
    struct hot_host *h = data;
    struct hot_module *m = h->current;
    if (!m || *h->seen == '!' || !m->app->step)
        return false;
    m->command = HOT_STEP;
    dispatch(m);
    return m->changed;
}

int main(int argc, char **argv) {
    if (argc < 3)
        return 1;
    struct hot_host h = {
        .manifest = argv[1],
        .argc = argc - 2,
        .argv = argv + 2,
    };
    if (!hot_update(&h)) {
        free(h.seen);
        return 1;
    }
    const sw_app error_window = {
        .name = "Swan build error",
        .width = 560,
        .height = 160,
    };
    const sw_app *a = h.current ? h.current->app : &error_window;
    /* The first module can be unloaded, so do not keep its strings. */
    char *name = a->name ? strdup(a->name) : NULL;
    char *theme = a->theme ? strdup(a->theme) : NULL;
    if ((a->name && !name) || (a->theme && !theme)) {
        free(name);
        free(theme);
        hot_close(h.current, 1);
        free(h.seen);
        return 1;
    }
    h.app.name = name;
    h.app.theme = theme;
    h.app.width = a->width;
    h.app.height = a->height;
    h.app.max_width = a->max_width;
    h.app.max_height = a->max_height;
    h.app.state = &h;
    h.app.draw = hot_draw;
    h.app.start = hot_start;
    h.app.step = hot_step;
    int status = sw_run(&h.app);
    /* sw_run already cancelled every event and freed the module's io. */
    h.io = NULL;
    if (h.current)
        h.current->io = NULL;
    status = hot_close(h.current, status);
    free(h.seen);
    free(name);
    free(theme);
    return status;
}
