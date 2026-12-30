/* sw_img: pictures from PNG, JPEG and SVG files.
 *
 * draw only names a picture. Once a frame is laid out, img_update looks which
 * are in sight and at what size, and has those decoded that it doesn't have
 * yet, one at a time, on a thread that lasts as long as that takes. What it
 * keeps is each picture scaled to the size it is shown at, not the original.
 *
 * The thread only touches its img_job. It is handed over by starting the thread
 * and taken back by joining it, so there is nothing to lock. An eventfd wakes
 * the event loop when it is done. In screenshots there is no loop, and
 * pictures are decoded on the spot.
 *
 * Only apps that call sw_img link this: see img_hook. */
#define _GNU_SOURCE
#include "picture.h"
#include "svg.h"
#include "window.h"
#include <errno.h>
#include <fcntl.h>
#include <malloc.h>
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/stat.h>
#include <unistd.h>

/* ms that a picture out of sight is kept. */
#ifndef IMG_KEEP
#define IMG_KEEP 10000
#endif

enum {
    IMG_LOOK = IMG_KEEP / 5,    /* how often to look for those */
    IMG_MOST_IDLE = 32 << 20,   /* bytes of them, whatever their age */
    IMG_MOST_PIXELS = 16 << 20, /* of one; larger, it is stretched */
    IMG_UNKNOWN = 64,           /* the size of a picture that isn't there */
};

/* Which file it was, and when it last changed. */
struct img_stamp {
    bool there;
    dev_t dev;
    ino_t ino;
    off_t size;
    struct timespec changed;
};

/* A picture as it is shown: part of it, or all, at one size. */
struct img_copy {
    struct img_copy *next;
    enum { IMG_WANTED, IMG_LOADING, IMG_READY } state;
    unsigned version; /* the file's */
    int w, h;
    struct picture_part part;
    uint32_t *pixels;
    bool shown;     /* in the last frame */
    unsigned order; /* in which it was first asked for */
    int64_t seen;   /* when it last was shown */
};

/* A picture that draw names, by its path or where it is in the executable. */
struct img_file {
    struct img_file *next;
    uint64_t hash;
    char *path; /* or NULL */
    const unsigned char *data, *end;
    bool live;       /* in the last frame */
    unsigned looked; /* the turn in which it was last checked */
    struct img_stamp stamp;
    unsigned version; /* goes up when the file changes; 0 before it is read */
    bool ok;          /* info is known, and it isn't broken */
    bool told;        /* what isn't drawn has been printed */
    struct picture_info info;
    struct img_copy *copies;
};

struct img_job {
    const char *path;
    struct picture_source source;
    struct img_stamp stamp;
    struct picture_info info;
    struct picture_part part;
    int w, h, tell;
    /* The result: pixels, or what is wrong. Neither if the file has changed. */
    uint32_t *pixels;
    const char *wrong;
    unsigned lacks; /* what in an SVG isn't drawn */
    bool changed;
    double took; /* ms */
};

struct image_store {
    struct app_run *run; /* NULL without an event loop */
    void (*also)(sw_ui *, bool closing);
    struct img_file *files, *last; /* the one asked for last */
    unsigned turn, order;
    bool busy;
    pthread_t thread;
    int fd, read, timer;
    uint64_t event;
    struct img_job job;
    struct img_file *job_file;
    struct img_copy *job_copy;
};

/* What the frame keeps for each image. */
struct img_use {
    struct img_file *file;
    bool contain, has_bg;
    struct img_copy *copy; /* or NULL for the placeholder */
    struct rect at;        /* in its box */
    struct picture_part part;
};

/* Decoding. */

static double img_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}

static struct img_stamp img_stamp(const struct stat *st) {
    return (struct img_stamp){ true, st->st_dev, st->st_ino, st->st_size,
                               st->st_mtim };
}

static bool img_same(const struct img_stamp *a, const struct img_stamp *b) {
    return a->there == b->there &&
           (!a->there ||
            (a->dev == b->dev && a->ino == b->ino && a->size == b->size &&
             a->changed.tv_sec == b->changed.tv_sec &&
             a->changed.tv_nsec == b->changed.tv_nsec));
}

/* Open a file and say which it is. Not a pipe, which would wait. */
static int img_open(const char *path, struct img_stamp *stamp,
                    const char **wrong) {
    struct stat st;
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOCTTY);

    *stamp = (struct img_stamp){ 0 };
    if (fd < 0 || fstat(fd, &st) < 0) {
        *wrong = strerror(errno);
    } else if (!S_ISREG(st.st_mode)) {
        *wrong = "it isn't a file";
    } else {
        *stamp = img_stamp(&st);
        return fd;
    }
    if (fd >= 0)
        close(fd);
    return -1;
}

/* Read all of the file. It may be changing, so what is read is only used if it
 * is still the same afterwards. */
static unsigned char *img_load(struct img_job *job) {
    struct img_stamp stamp;
    struct stat st;
    int fd = img_open(job->path, &stamp, &job->wrong);

    if (fd < 0) {
        job->changed = true;
        return NULL;
    }
    size_t size = (size_t)stamp.size, got = 0;
    unsigned char *data = NULL;
    if (img_same(&stamp, &job->stamp) && size && size <= PICTURE_MOST_BYTES)
        data = malloc(size);
    while (data && got < size) {
        ssize_t n = read(fd, data + got, size - got);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break;
        got += (size_t)n;
    }
    bool same = fstat(fd, &st) == 0;
    if (same) {
        stamp = img_stamp(&st);
        same = img_same(&stamp, &job->stamp);
    }
    close(fd);
    if (data && got == size && same) {
        job->source = (struct picture_source){ .data = data, .size = size };
        return data;
    }
    free(data);
    job->changed = !same;
    job->wrong = "it can't be read";
    return NULL;
}

static void img_decode(struct img_job *job) {
    double start = img_ms();
    unsigned char *data = NULL;

    if (job->path && !(data = img_load(job)))
        return;
    job->pixels = malloc((size_t)job->w * (size_t)job->h * sizeof(uint32_t));
    job->wrong =
        job->pixels ? sw__picture_draw(&job->source, &job->info, job->part,
                                       job->pixels, job->w, job->h, &job->lacks)
                    : "out of memory";
    if (job->wrong) {
        free(job->pixels);
        job->pixels = NULL;
    }
    free(data);
    /* The original took a lot for a moment. Don't hold on to it. */
    malloc_trim(0);
    job->took = img_ms() - start;
}

static void *img_thread(void *arg) {
    struct img_job *job = arg;
    uint64_t one = 1;

    img_decode(job);
    while (write(job->tell, &one, sizeof one) < 0 && errno == EINTR) {
    }
    return NULL;
}

/* The files. */

static void img_complain(const struct img_file *file, const char *wrong) {
    fprintf(stderr, "swan: sw_img: %s: %s\n",
            file->path ? file->path : "a SW_IMAGE", wrong);
}

/* Better than to show an SVG wrong without a word. */
static void img_tell(struct img_file *file, unsigned lacks) {
    const char *name, *before = "";

    if (!lacks || file->told)
        return;
    file->told = true;
    fprintf(stderr, "swan: sw_img: %s: not drawn: ",
            file->path ? file->path : "a SW_IMAGE");
    for (int i = 0; (name = sw__svg_lack(i)); i++)
        if (lacks & 1u << i) {
            fprintf(stderr, "%s%s", before, name);
            before = ", ";
        }
    fputc('\n', stderr);
}

/* Is it still the same file? If not, read its size again. Once a frame. */
static void img_look(struct image_store *s, struct img_file *file) {
    struct picture_source source = { .fd = -1 };
    const char *wrong = NULL;
    struct img_stamp now = { 0 };
    struct stat st;

    if (file->looked == s->turn && file->version)
        return;
    file->looked = s->turn;
    if (file->path && !*file->path)
        return; /* there is no picture, and that is fine */
    if (file->path && stat(file->path, &st) == 0)
        now = img_stamp(&st);
    if (file->version && img_same(&now, &file->stamp))
        return;
    file->version++;
    file->ok = file->told = false;
    if (file->path) {
        source.fd = img_open(file->path, &file->stamp, &wrong);
        source.size = (size_t)file->stamp.size;
        if (source.fd < 0)
            file->stamp = now;
    } else {
        source.data = file->data;
        source.size = (size_t)(file->end - file->data);
    }
    if (!wrong)
        wrong = sw__picture_info(&source, &file->info);
    if (source.fd >= 0)
        close(source.fd);
    file->ok = !wrong;
    if (wrong)
        img_complain(file, wrong);
}

static struct img_file *img_file(struct image_store *s, sw_image image) {
    uint64_t hash = UINT64_C(14695981039346656037);

    for (const char *c = image.path; c && *c; c++)
        hash = (hash ^ (unsigned char)*c) * UINT64_C(1099511628211);
    if (!image.path)
        hash = (uint64_t)(uintptr_t)image.data;
    /* Usually it is the one after the last. */
    struct img_file *file = s->last ? s->last->next : NULL;
    struct img_file **end = &s->files;
    for (int pass = 0; pass < 2; pass++) {
        for (; file; file = file->next) {
            if (file->hash == hash && !file->path == !image.path &&
                (image.path ? !strcmp(file->path, image.path)
                            : file->data == image.data))
                return s->last = file;
        }
        file = s->files;
    }
    file = calloc(1, sizeof *file);
    if (!file || (image.path && !(file->path = strdup(image.path)))) {
        free(file);
        return NULL;
    }
    file->hash = hash;
    file->data = image.data;
    file->end = image.end;
    if (s->last) {
        file->next = s->last->next;
        end = &s->last->next;
    }
    *end = file;
    return s->last = file;
}

static size_t img_bytes(const struct img_copy *copy) {
    return (size_t)copy->w * (size_t)copy->h * sizeof *copy->pixels;
}

/* Free the copies that were last shown before then, or any that are neither
 * shown nor ready, and the files that nothing asks for any more. Returns the
 * bytes that are kept though they aren't in sight. */
static size_t img_free(struct image_store *s, int64_t then, int64_t *oldest) {
    size_t idle = 0;

    for (struct img_file **f = &s->files, *file; (file = *f);) {
        for (struct img_copy **c = &file->copies, *copy; (copy = *c);) {
            if (!copy->shown && copy->state != IMG_LOADING &&
                (copy->state == IMG_WANTED || copy->seen <= then)) {
                *c = copy->next;
                free(copy->pixels);
                free(copy);
                continue;
            }
            if (!copy->shown && copy->state == IMG_READY) {
                idle += img_bytes(copy);
                if (copy->seen < *oldest)
                    *oldest = copy->seen;
            }
            c = &copy->next;
        }
        if (!file->live && !file->copies) {
            *f = file->next;
            free(file->path);
            free(file);
            s->last = NULL;
            continue;
        }
        f = &file->next;
    }
    return idle;
}

static bool img_tidy(sw_io *io, void *data) {
    struct app_run *run = data;
    struct image_store *s = run->window.ui.images;
    int64_t oldest = INT64_MAX;

    if (!img_free(s, io_now() - IMG_KEEP, &oldest)) {
        sw_io_cancel(io, s->timer);
        s->timer = 0;
    }
    return false;
}

/* Not too many out of sight, and none for long. */
static void img_limit(struct image_store *s) {
    int64_t then = -1, oldest = INT64_MAX;
    size_t idle;

    while ((idle = img_free(s, then, &oldest)) > IMG_MOST_IDLE) {
        then = oldest;
        oldest = INT64_MAX;
    }
    if (idle && s->run && !s->timer)
        s->timer = sw_io_every(&s->run->io, IMG_LOOK, img_tidy);
}

/* Which to decode, and what to do with the result. */

static struct img_copy *img_next(struct image_store *s,
                                 struct img_file **owner) {
    struct img_copy *next = NULL;

    for (struct img_file *file = s->files; file; file = file->next)
        for (struct img_copy *c = file->copies; c; c = c->next)
            if (file->ok && c->state == IMG_WANTED && c->shown &&
                (!next || (int)(c->order - next->order) < 0)) {
                next = c;
                *owner = file;
            }
    return next;
}

static void img_set_job(struct image_store *s, struct img_file *file,
                        struct img_copy *copy) {
    s->job = (struct img_job){
        .path = file->path,
        .source = { .data = file->data,
                    .size = (size_t)(file->end - file->data) },
        .stamp = file->stamp,
        .info = file->info,
        .part = copy->part,
        .w = copy->w,
        .h = copy->h,
        .tell = s->fd,
    };
    s->job_file = file;
    s->job_copy = copy;
    copy->state = IMG_LOADING;
}

static void img_finish(struct image_store *s) {
    struct img_file *file = s->job_file;
    struct img_copy *copy = s->job_copy;

    copy->pixels = s->job.pixels;
    copy->state = copy->pixels ? IMG_READY : IMG_WANTED;
    if (!copy->pixels)
        copy->shown = false; /* so img_free takes it */
    copy->seen = io_now();
    if (copy->version != file->version)
        return; /* it is out of date already */
    if (s->job.changed) {
        /* Look again in the next frame. */
        file->stamp = (struct img_stamp){ .size = -1, .there = true };
    } else if (!copy->pixels) {
        file->ok = false;
        img_complain(file, s->job.wrong);
    } else {
        img_tell(file, s->job.lacks);
    }
    if (copy->pixels && s->run && s->run->debug) {
        fprintf(stderr,
                "swan: sw_img: %s: %g x %g, shown at %d x %d, took %.1f ms\n",
                file->path ? file->path : "a SW_IMAGE",
                (double)file->info.width, (double)file->info.height, copy->w,
                copy->h, s->job.took);
    }
}

static bool img_done(sw_io *io, void *data, ptrdiff_t n);

/* Without an event loop, or if there can't be a thread, do it here. */
static void img_start(struct image_store *s) {
    struct img_file *file;
    struct img_copy *copy;

    while (!s->busy && (copy = img_next(s, &file))) {
        img_set_job(s, file, copy);
        if (s->run && s->fd < 0)
            s->fd = s->job.tell = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
        if (s->fd >= 0)
            s->read = sw_io_read(&s->run->io, s->fd, &s->event, sizeof s->event,
                                 img_done);
        if (s->read) {
            /* Signals are for the app's own thread. */
            sigset_t all, old;
            sigfillset(&all);
            pthread_sigmask(SIG_SETMASK, &all, &old);
            s->busy = !pthread_create(&s->thread, NULL, img_thread, &s->job);
            pthread_sigmask(SIG_SETMASK, &old, NULL);
        }
        if (!s->busy) {
            if (s->read)
                sw_io_cancel(&s->run->io, s->read);
            s->read = 0;
            img_decode(&s->job);
            img_finish(s);
        }
    }
}

static bool img_done(sw_io *io, void *data, ptrdiff_t n) {
    struct app_run *run = data;
    struct image_store *s = run->window.ui.images;

    (void)io;
    (void)n;
    s->read = 0;
    pthread_join(s->thread, NULL);
    s->busy = false;
    img_finish(s);
    bool shown = s->job_file->live;
    img_start(s);
    img_limit(s);
    return shown;
}

/* Where the picture goes in a box of w x h, and which part of it. */
static void img_fit(struct img_use *use, int w, int h) {
    float pw = use->file->info.width, ph = use->file->info.height;
    float x = (float)w / pw, y = (float)h / ph;

    use->at = (struct rect){ 0, 0, w, h };
    use->part = (struct picture_part){ 0, 0, pw, ph };
    if (use->contain) {
        float scale = fminf(x, y);
        use->at.w = (int)fmaxf(1, floorf(pw * scale + 0.5f));
        use->at.h = (int)fmaxf(1, floorf(ph * scale + 0.5f));
        use->at.x = (w - use->at.w) / 2;
        use->at.y = (h - use->at.h) / 2;
    } else {
        float scale = fmaxf(x, y);
        use->part.w = fminf(pw, (float)w / scale);
        use->part.h = fminf(ph, (float)h / scale);
        use->part.x = (pw - use->part.w) / 2;
        use->part.y = (ph - use->part.h) / 2;
    }
}

static bool img_matches(const struct img_copy *c, const struct img_use *use,
                        int w, int h) {
    return c->version == use->file->version && c->w == w && c->h == h &&
           c->part.x == use->part.x && c->part.y == use->part.y &&
           c->part.w == use->part.w && c->part.h == use->part.h;
}

static uint32_t img_place(sw_ui *ui, void *data,
                          const struct image_spot *spot) {
    struct image_store *s = ui->images;
    struct img_use *use = data;
    struct img_file *file = use->file;

    use->copy = NULL;
    use->has_bg = spot->has_bg;
    if (!file)
        return 0;
    file->live = true;
    if (!spot->shown || spot->w <= 0 || spot->h <= 0)
        return 0;
    img_look(s, file);
    if (!file->ok)
        return 0;
    img_fit(use, spot->w, spot->h);
    int w = use->at.w, h = use->at.h;
    while ((int64_t)w * h > IMG_MOST_PIXELS) {
        w = (w + 1) / 2;
        h = (h + 1) / 2;
    }

    struct img_copy *exact = NULL, *best = NULL;
    for (struct img_copy *c = file->copies; c; c = c->next) {
        if (img_matches(c, use, w, h))
            exact = c;
        if (c->state == IMG_READY && (!best || c->order > best->order))
            best = c;
    }
    if (!exact && (exact = calloc(1, sizeof *exact))) {
        *exact = (struct img_copy){ .next = file->copies,
                                    .version = file->version,
                                    .w = w,
                                    .h = h,
                                    .part = use->part,
                                    .order = ++s->order };
        file->copies = exact;
    }
    if (!exact)
        return 0;
    exact->shown = true;
    if (!s->run)
        img_start(s);
    /* Until it is ready, the last one at another size. */
    use->copy = exact->state == IMG_READY ? exact : file->ok ? best : NULL;
    if (use->copy)
        use->copy->shown = true;
    return use->copy ? use->copy->order : 0;
}

static void img_paint(const sw_canvas *canvas, const void *data, size_t bytes) {
    const struct img_use *use = data;
    const struct img_copy *copy = use->copy;

    (void)bytes;
    if (use->has_bg || !copy)
        sw_canvas_fill(canvas, (sw_rect){ 0, 0, canvas->width, canvas->height },
                       use->has_bg ? canvas->color : canvas->track);
    if (!copy)
        return;
    struct stretch from = { copy->w, copy->h, 0, 0, 1, 1 };
    if (copy->w != use->at.w || copy->h != use->at.h ||
        memcmp(&copy->part, &use->part, sizeof use->part)) {
        /* Pixels of the copy for each of the picture's. */
        float across = (float)copy->w / copy->part.w;
        float down = (float)copy->h / copy->part.h;
        from.x = (use->part.x - copy->part.x) * across;
        from.y = (use->part.y - copy->part.y) * down;
        from.step_x = use->part.w * across / (float)use->at.w;
        from.step_y = use->part.h * down / (float)use->at.h;
    }
    sw__canvas_image(canvas, use->at, copy->pixels, from);
}

static void img_close(sw_ui *ui) {
    struct image_store *s = ui->images;

    /* It can't be stopped, and has the file in its hands. */
    if (s->busy) {
        pthread_join(s->thread, NULL);
        s->job_copy->state = IMG_READY;
        s->job_copy->pixels = s->job.pixels;
    }
    if (s->run) {
        sw_io_cancel(&s->run->io, s->read);
        sw_io_cancel(&s->run->io, s->timer);
    }
    if (s->fd >= 0)
        close(s->fd);
    for (struct img_file *file = s->files; file; file = file->next) {
        file->live = false;
        for (struct img_copy *c = file->copies; c; c = c->next)
            c->shown = false;
    }
    int64_t oldest = INT64_MAX;
    img_free(s, INT64_MAX, &oldest);
    free(s);
    ui->images = NULL;
    ui->update_surfaces = NULL;
}

static void img_update(sw_ui *ui, bool closing) {
    struct image_store *s = ui->images;

    if (s->also)
        s->also(ui, closing);
    if (closing) {
        img_close(ui);
        return;
    }
    int64_t now = io_now();
    for (struct img_file *file = s->files; file; file = file->next) {
        file->live = false;
        for (struct img_copy *c = file->copies; c; c = c->next) {
            if (c->shown)
                c->seen = now;
            c->shown = false;
        }
    }
    sw__place_images(ui, img_paint, img_place);
    s->turn++;
    img_start(s);
    img_limit(s);
}

/* Read through a volatile, as in surface.c, so that other apps don't link any
 * of this. */
static void (*const volatile img_hook)(sw_ui *, bool) = img_update;

static struct image_store *img_store(sw_ui *ui) {
    if (!ui->images && (ui->images = calloc(1, sizeof *ui->images))) {
        ui->images->run = ui->shared ? ui->shared->app : NULL;
        ui->images->fd = -1;
        ui->images->also = ui->update_surfaces;
        ui->update_surfaces = img_hook;
    }
    return ui->images;
}

/* The last sw_s.object_ style, also in an SW_STYLE. */
static bool img_contains(const sw_style *styles, int count, bool contain) {
    for (int i = 0; i < count; i++) {
        const sw_style *s = &styles[i];
        if (s->kind == SW__BUNDLE && s->list[0].kind == SW__BUNDLE_START)
            contain = img_contains(s->list + 1, s->count, contain);
        else if (s->kind == SW__ARRAY)
            contain = img_contains(s->list, s->count, contain);
        else if (s->kind == SW__DOTTED || s->kind == SW__FILLED)
            contain = s->kind == SW__DOTTED;
    }
    return contain;
}

void sw_img_with(sw_ui *ui, sw_image image, const sw_style *styles, int count) {
    if (!image.path && !image.data) {
        fputs("swan: sw_img: the path is NULL; pass \"\" for no picture\n",
              stderr);
        abort();
    }
    /* Outside of draw, sw__add_image says so. */
    struct image_store *s = ui && ui->in_frame ? img_store(ui) : NULL;
    struct img_file *file = s ? img_file(s, image) : NULL;
    struct img_use use = {
        .file = file,
        .contain = styles && img_contains(styles, count, false),
    };
    struct image_node node = { img_paint, &use, sizeof use };
    int id = sw__add_image(ui, &node, styles, count);
    if (file)
        file->live = true;
    if (sw__image_is_sized(ui, id))
        return;
    float w = IMG_UNKNOWN, h = IMG_UNKNOWN;
    if (file)
        img_look(s, file);
    if (file && file->ok) {
        w = file->info.width;
        h = file->info.height;
    }
    sw__size_image(ui, id, w, h);
}
