/* swan agent explore: try what a user could do, in every order.
 *
 * An app's state can't be copied or put back, as swan doesn't know where it
 * all is. So each try is a fork of the app as it was at the start, which does
 * some steps, says what could be done next, and ends. The parent only keeps
 * lists of steps. Timers and tasks are steps as well: the clock stands still
 * and tasks are held, so that nothing depends on how fast it all is.
 *
 * There are always more orders than time, so those that lead to a screen that
 * looks new come first, and half of the time goes to the others. */
#define _GNU_SOURCE
#include "shot.h"
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum {
    MOST_WORKERS = 4,
    MOST_NEXT = 48,      /* steps to try after one */
    STEP_SIZE = 200,     /* bytes */
    MOST_SAME = 3,       /* controls with the same text to try */
    MOST_FOUND = 5,      /* problems to report */
    MOST_TURNS = 100000, /* of the loop, in one wait */
    LONG_WAIT = 3600,    /* seconds */
    MOST_SECONDS = 20,   /* seconds that a try may take */
    MOST_LINES = 12,     /* lines */
};

enum outcome { TRY_DIED, TRY_OK, TRY_BROKEN, TRY_LOST };

/* What a try tells, in memory that both have. */
struct answer {
    enum outcome outcome;
    bool holds;  /* a task was held on the way */
    bool misfit; /* something doesn't fit, which is no reason to stop there */
    uint64_t looks;
    char broken[STEP_SIZE];
    int count;
    char next[MOST_NEXT][STEP_SIZE];
};

/* The steps that lead somewhere: one after those of another. */
struct path {
    int before; /* or -1 */
    int depth;
    char *step;
};

struct queue {
    int *at;
    int first, count, room;
};

struct found {
    char *what;
    int path;
};

struct explorer {
    struct actor *a;
    const char *texts, *skip;
    struct path *paths;
    int path_count, path_room;
    struct queue fresh, rest;
    uint64_t *seen;
    int seen_count, seen_room;
    struct found found[MOST_FOUND];
    int found_count;
};

struct worker {
    pid_t pid;
    int path;
    struct answer *answer;
    int errors; /* its stderr */
};

static double seconds_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static void grow(void **at, int *room, int count, size_t size) {
    if (count <= *room)
        return;
    *room = count * 2 + 64;
    *at = realloc(*at, (size_t)*room * size);
    if (!*at)
        abort();
}

/* In a try. */

static void explore_hash(uint64_t *h, const char *text) {
    for (; *text; text++)
        *h = (*h ^ (unsigned char)*text) * 0x100000001b3u;
    *h = (*h ^ 0xff) * 0x100000001b3u;
}

/* A screen looks the same with other numbers, but 0 is special. */
static void explore_hash_plain(uint64_t *h, const char *text) {
    char plain[128];
    size_t n = 0;

    while (*text && n + 1 < sizeof plain) {
        if (*text < '0' || *text > '9') {
            plain[n++] = *text++;
            continue;
        }
        bool zero = true;
        for (; *text >= '0' && *text <= '9'; text++)
            zero &= *text == '0';
        plain[n++] = zero ? '0' : '1';
    }
    plain[n] = 0;
    explore_hash(h, plain);
}

struct looker {
    struct explorer *e;
    struct answer *answer;
    struct ui_item seen[128];
    int seen_count;
    bool focused;
};

static bool has_line(const char *lines, const char *text) {
    size_t len = strlen(text);

    for (; *lines; lines += strcspn(lines, "\n") + 1) {
        if (strcspn(lines, "\n") == len && !strncmp(lines, text, len))
            return true;
    }
    return false;
}

static void add_next(struct answer *answer, const char *step) {
    if (answer->count < MOST_NEXT)
        snprintf(answer->next[answer->count++], STEP_SIZE, "%s", step);
}

static bool look(void *data, const struct ui_item *item) {
    struct looker *l = data;
    struct answer *answer = l->answer;
    const struct rect *shown = &item->shown;
    bool field =
        !strcmp(item->role, "input") || !strcmp(item->role, "textarea");
    bool text = !strcmp(item->role, "label") || !strcmp(item->role, "text");
    int same = 0;
    char where[STEP_SIZE / 2], step[STEP_SIZE];

    explore_hash(&answer->looks, item->role);
    explore_hash_plain(&answer->looks, item->text);
    explore_hash(&answer->looks, item->state);
    explore_hash(&answer->looks, item->disabled ? "disabled" : "");
    l->focused |= item->focused;
    if (text || item->disabled || shown->w <= 0 || shown->h <= 0 ||
        has_line(l->e->skip, item->text))
        return false;
    /* On what is chosen already, a click does nothing. */
    if ((!strcmp(item->role, "tab") || !strcmp(item->role, "radio")) &&
        !strcmp(item->state, "on"))
        return false;
    for (int i = 0; i < l->seen_count; i++)
        same += !strcmp(l->seen[i].role, item->role) &&
                !strcmp(l->seen[i].text, item->text);
    if (same >= MOST_SAME || l->seen_count == 128)
        return false;
    l->seen[l->seen_count++] = *item;

    /* By its text if there is only one, for whoever reads it. */
    if (!same && !field && *item->text && strlen(item->text) < 40 &&
        !strchr(item->text, '\n') && strcmp(item->role, "range") != 0 &&
        strcmp(item->role, "pad") != 0 && strcmp(item->role, "div") != 0 &&
        strcmp(item->role, "space") != 0)
        snprintf(where, sizeof where, "%s:%s", item->role, item->text);
    else
        snprintf(where, sizeof where, "%d,%d", shown->x + shown->w / 2,
                 shown->y + shown->h / 2);
    if (!field) {
        snprintf(step, sizeof step, "click %s", where);
        add_next(answer, step);
    }
    if (!strcmp(item->role, "range") || !strcmp(item->role, "pad")) {
        snprintf(step, sizeof step, "click %d,%d", shown->x + 1,
                 shown->y + 1 + (shown->h - 2) / 2);
        add_next(answer, step);
        snprintf(step, sizeof step, "click %d,%d", shown->x + shown->w - 2,
                 shown->y + 1 + (shown->h - 2) / 2);
        add_next(answer, step);
    }
    if (field) {
        const char *texts = l->e->texts;
        for (; *texts; texts += strcspn(texts, "\n") + 1) {
            char typed[81] = "";
            size_t len = strcspn(texts, "\n");
            memcpy(typed, texts, len < 80 ? len : 80);
            snprintf(step, sizeof step, "click %s\nkey ctrl+a\ntype %s", where,
                     typed);
            add_next(answer, step);
        }
        if (*item->text) {
            snprintf(step, sizeof step, "click %s\nkey ctrl+a\nkey delete",
                     where);
            add_next(answer, step);
        }
    }
    return false;
}

static void look_around(struct explorer *e, struct answer *answer) {
    struct actor *a = e->a;
    struct looker *l = calloc(1, sizeof *l);
    const char *const *keys;
    char step[STEP_SIZE];
    int64_t now = io_now(), end = now + (int64_t)LONG_WAIT * 1000;
    int64_t due = io_next(a->loop, end);

    if (!l)
        abort();
    *l = (struct looker){ .e = e, .answer = answer };
    answer->looks = 0xcbf29ce484222325u;
    ui_items(a->ui, look, l);
    int count = shot_shortcuts(&keys);
    for (int i = 0; i < count; i++) {
        /* What is typed goes to the field that has the focus. */
        if (has_line(e->skip, keys[i]) ||
            (l->focused && !strcmp(keys[i], "space")))
            continue;
        snprintf(step, sizeof step, "key %s", keys[i]);
        add_next(answer, step);
    }
    if (l->focused)
        add_next(answer, "key enter");
    if (due < end || a->ui->app->step) {
        /* The next timer, and all that comes later. */
        double wait = due < end ? (double)(due - now) / 1000 : 1;
        snprintf(step, sizeof step, "wait %g", wait);
        add_next(answer, step);
        snprintf(step, sizeof step, "wait %d", LONG_WAIT);
        add_next(answer, step);
        /* A little more, so that nothing is due just then. */
        snprintf(step, sizeof step, "sleep %d.123", LONG_WAIT);
        add_next(answer, step);
        explore_hash(&answer->looks, "timer");
    }
    if (io_holds(a->loop)) {
        add_next(answer, "tasks run\ntasks hold");
        explore_hash(&answer->looks, "held");
    }
    free(l);
}

/* Does the lines of a step. */
static bool do_step(struct actor *a, const char *step) {
    char *lines = strdup(step), *rest = lines, *line;
    bool ok = true;

    if (!lines)
        abort();
    while (ok && (line = strsep(&rest, "\n"))) {
        a->turns = MOST_TURNS;
        ok = shot_line(a, "explore", line);
    }
    free(lines);
    return ok;
}

static _Noreturn void try_steps(struct explorer *e, struct worker *w,
                                const char *const *steps, int count) {
    struct actor *a = e->a;
    struct answer *answer = w->answer;
    const char *broken = shot_broken(a);

    dup2(w->errors, STDERR_FILENO);
    alarm(MOST_SECONDS);
    a->loop->hold = NULL;
    do_step(a, "tasks hold");
    for (int i = 0; !broken && i < count; i++) {
        /* If it ends in here, it was this step. */
        answer->outcome = TRY_DIED;
        bool ok = do_step(a, steps[i]);
        answer->holds |= io_holds(a->loop);
        if (!ok) {
            broken = shot_broken(a);
            if (!broken) {
                answer->outcome = TRY_LOST;
                _exit(0);
            }
        }
    }
    if (broken) {
        snprintf(answer->broken, sizeof answer->broken, "%s", broken);
        answer->outcome = TRY_BROKEN;
        _exit(0);
    }
    answer->misfit = ui_report_overflow(a->ui) > 0;
    look_around(e, answer);
    answer->outcome = TRY_OK;
    _exit(0);
}

/* The parent. */

static int add_path(struct explorer *e, int before, const char *step) {
    grow((void **)&e->paths, &e->path_room, e->path_count + 1,
         sizeof *e->paths);
    char *copy = strdup(step);
    if (!copy)
        abort();
    e->paths[e->path_count] = (struct path){
        before,
        before < 0 ? 0 : e->paths[before].depth + 1,
        copy,
    };
    return e->path_count++;
}

static void push(struct queue *q, int path) {
    grow((void **)&q->at, &q->room, q->count + 1, sizeof *q->at);
    q->at[q->count++] = path;
}

static bool is_new(struct explorer *e, uint64_t looks) {
    for (int i = 0; i < e->seen_count; i++)
        if (e->seen[i] == looks)
            return false;
    grow((void **)&e->seen, &e->seen_room, e->seen_count + 1, sizeof *e->seen);
    e->seen[e->seen_count++] = looks;
    return true;
}

/* The steps to path, to free (the array only). The first path is none. */
static const char **steps_to(const struct explorer *e, int path) {
    int count = e->paths[path].depth;
    const char **steps = calloc((size_t)count + 1, sizeof *steps);

    if (!steps)
        abort();
    for (int i = count; i > 0; path = e->paths[path].before)
        steps[--i] = e->paths[path].step;
    return steps;
}

static void begin_try(struct explorer *e, struct worker *w,
                      const char *const *steps, int count) {
    w->answer->outcome = TRY_DIED;
    w->answer->misfit = w->answer->holds = false;
    w->answer->count = 0;
    if (ftruncate(w->errors, 0) || lseek(w->errors, 0, SEEK_SET))
        abort();
    fflush(NULL);
    w->pid = fork();
    if (w->pid < 0) {
        perror("swan: fork");
        exit(1);
    }
    if (!w->pid)
        try_steps(e, w, steps, count);
}

static char *read_errors(const struct worker *w) {
    char *text = calloc(1, 8192);
    if (!text)
        abort();
    if (pread(w->errors, text, 8191, 0) < 0)
        *text = 0;
    return text;
}

/* What went wrong, in a line that is the same each time, or NULL. To free. */
static char *verdict(const struct worker *w, int status) {
    char *errors = read_errors(w), *what = NULL, *line;

    if (w->answer->outcome == TRY_BROKEN) {
        if (asprintf(&what, "the app's rules: %s", w->answer->broken) < 0)
            abort();
    } else if (WIFSIGNALED(status) && WTERMSIG(status) == SIGALRM) {
        what = strdup("the app is stuck");
    } else if ((line = strstr(errors, "SUMMARY: ")) ||
               (line = strstr(errors, "runtime error: "))) {
        while (line > errors && line[-1] != '\n')
            line--;
        line[strcspn(line, "\n")] = 0;
        what = strdup(line);
    } else if (WIFSIGNALED(status)) {
        line = strstr(errors, "swan: ");
        if (line)
            line[strcspn(line, "\n")] = 0;
        if (asprintf(&what, "the app crashed: %s",
                     line ? line : strsignal(WTERMSIG(status))) < 0)
            abort();
    } else if (w->answer->outcome == TRY_DIED && WEXITSTATUS(status)) {
        if (asprintf(&what, "the app ended with status %d",
                     WEXITSTATUS(status)) < 0)
            abort();
    } else if (w->answer->misfit) {
        errors[strcspn(errors, "\n")] = 0;
        what = strdup(errors);
    }
    free(errors);
    return what;
}

/* The same place and kind, whatever the numbers. */
static bool same_problem(const char *a, const char *b) {
    uint64_t one = 1, two = 1;
    explore_hash_plain(&one, a);
    explore_hash_plain(&two, b);
    return one == two;
}

/* Without the steps that it doesn't take. */
static int shorten(struct explorer *e, struct worker *w, const char **steps,
                   int count, const char *what) {
    for (int i = count - 1; i >= 0; i--) {
        const char *left_out = steps[i];
        int status;
        memmove(steps + i, steps + i + 1,
                (size_t)(count - i - 1) * sizeof *steps);
        begin_try(e, w, steps, count - 1);
        while (waitpid(w->pid, &status, 0) < 0 && errno == EINTR) {
        }
        char *now = verdict(w, status);
        if (now && same_problem(now, what)) {
            count--;
        } else {
            memmove(steps + i + 1, steps + i,
                    (size_t)(count - i - 1) * sizeof *steps);
            steps[i] = left_out;
        }
        free(now);
    }
    return count;
}

/* As flags of swan agent check. */
static void print_steps(const char *const *steps, int count) {
    if (!count)
        fprintf(stderr, " at the start");
    for (int i = 0; i < count; i++) {
        const char *at = steps[i];
        while (*at) {
            int len = (int)strcspn(at, "\n"), word = (int)strcspn(at, " ");
            fprintf(stderr, " --%.*s ", word, at);
            const char *value = at + word + 1;
            int size = len - word - 1;
            bool plain = strspn(value, "abcdefghijklmnopqrstuvwxyz"
                                       "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"
                                       ".,:+_") >= (size_t)size;
            if (!plain)
                putc('\'', stderr);
            for (int k = 0; k < size; k++) {
                if (value[k] == '\'')
                    fprintf(stderr, "'\\''");
                else
                    putc(value[k], stderr);
            }
            if (!plain)
                putc('\'', stderr);
            at += len + (at[len] == '\n');
        }
    }
    putc('\n', stderr);
}

static void report_found(struct explorer *e, struct worker *w) {
    for (int i = 0; i < e->found_count; i++) {
        struct found *f = &e->found[i];
        const char **steps = steps_to(e, f->path);
        int count = shorten(e, w, steps, e->paths[f->path].depth, f->what);
        int status;

        begin_try(e, w, steps, count);
        while (waitpid(w->pid, &status, 0) < 0 && errno == EINTR) {
        }
        fprintf(stderr,
                "%s%s\n  after:", strncmp(f->what, "swan: ", 6) ? "swan: " : "",
                f->what);
        if (w->answer->holds)
            fprintf(stderr, " --tasks hold");
        print_steps(steps, count);
        if (strstr(f->what, "SUMMARY") || strstr(f->what, "runtime error")) {
            char *errors = read_errors(w), *rest = errors, *line;
            for (int n = 0; n < MOST_LINES && (line = strsep(&rest, "\n")); n++)
                fprintf(stderr, "  | %s\n", line);
            free(errors);
        }
        free(steps);
    }
}

static void take_answer(struct explorer *e, struct worker *w, int status) {
    struct answer *answer = w->answer;
    char *what = verdict(w, status);

    if (what) {
        int i = 0;
        while (i < e->found_count && !same_problem(e->found[i].what, what))
            i++;
        if (i == e->found_count && i < MOST_FOUND)
            e->found[e->found_count++] = (struct found){ what, w->path };
        else
            free(what);
    }
    if (answer->outcome != TRY_OK)
        return;
    struct queue *q = is_new(e, answer->looks) ? &e->fresh : &e->rest;
    for (int i = 0; i < answer->count; i++)
        push(q, add_path(e, w->path, answer->next[i]));
}

/* The next to try, or -1. */
static int take_path(struct explorer *e, int turn) {
    struct queue *a = turn % 2 ? &e->rest : &e->fresh;
    struct queue *b = turn % 2 ? &e->fresh : &e->rest;
    struct queue *q = a->first < a->count ? a : b;

    return q->first < q->count ? q->at[q->first++] : -1;
}

static int least_depth(const struct explorer *e, const struct queue *q,
                       int least) {
    for (int i = q->first; i < q->count; i++)
        if (e->paths[q->at[i]].depth < least)
            least = e->paths[q->at[i]].depth;
    return least;
}

bool shot_explore(struct actor *a, double seconds, const char *texts,
                  const char *skip) {
    struct explorer e = {
        .a = a,
        .texts = *texts ? texts : "1\n100\n0\n-5\nabc\n \n99999999999\n",
        .skip = skip,
    };
    struct worker workers[MOST_WORKERS] = { 0 };
    long cores = sysconf(_SC_NPROCESSORS_ONLN);
    int count = cores < 1              ? 1
                : cores > MOST_WORKERS ? MOST_WORKERS
                                       : (int)cores;
    double start = seconds_now();
    int tries = 0, busy = 0;

    /* A fork has only the thread that forks. */
    a->loop->hold = NULL;
    io_finish_held(a->loop);
    for (int i = 0; i < count; i++) {
        workers[i].answer =
            mmap(NULL, sizeof(struct answer), PROT_READ | PROT_WRITE,
                 MAP_SHARED | MAP_ANONYMOUS, -1, 0);
        workers[i].errors = memfd_create("swan-errors", MFD_CLOEXEC);
        if (workers[i].answer == MAP_FAILED || workers[i].errors < 0) {
            perror("swan: explore");
            return false;
        }
    }
    push(&e.fresh, add_path(&e, -1, ""));
    for (;;) {
        for (int i = 0; i < count; i++) {
            struct worker *w = &workers[i];
            if (w->pid || e.found_count == MOST_FOUND ||
                seconds_now() - start > seconds)
                continue;
            w->path = take_path(&e, tries);
            if (w->path < 0)
                break;
            const char **steps = steps_to(&e, w->path);
            begin_try(&e, w, steps, e.paths[w->path].depth);
            free(steps);
            tries++;
            busy++;
        }
        if (!busy)
            break;
        int status;
        pid_t pid = waitpid(-1, &status, 0);
        for (int i = 0; pid > 0 && i < count; i++) {
            if (workers[i].pid == pid) {
                workers[i].pid = 0;
                busy--;
                take_answer(&e, &workers[i], status);
            }
        }
    }
    double took = seconds_now() - start;
    report_found(&e, &workers[0]);
    int most = 1 << 30;
    int least = least_depth(&e, &e.rest, least_depth(&e, &e.fresh, most));
    if (least == most)
        printf("explored all that it can do");
    else
        printf("explored every order of up to %d steps, and some longer",
               least - 1);
    printf(": %d tries, %d different screens, %.1f s, %d problem%s\n", tries,
           e.seen_count, took, e.found_count, e.found_count == 1 ? "" : "s");
    fflush(stdout);
    for (int i = 0; i < count; i++) {
        munmap(workers[i].answer, sizeof(struct answer));
        close(workers[i].errors);
    }
    for (int i = 0; i < e.path_count; i++)
        free(e.paths[i].step);
    for (int i = 0; i < e.found_count; i++)
        free(e.found[i].what);
    free(e.paths);
    free(e.fresh.at);
    free(e.rest.at);
    free(e.seen);
    return !e.found_count;
}
