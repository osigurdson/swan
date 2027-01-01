/* Settings that an app keeps from one run to the next: a few named values in
 * a small TOML file.
 *
 * Each value is compared with a copy once per turn of the event loop, and
 * saved a moment after it changed. Saving reads the file again and replaces
 * only the lines of values that changed here. So it loses neither what another
 * window of the app saved, nor lines that this version doesn't know. */
#define _GNU_SOURCE
#include "io.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

enum { KEEP_DELAY = 500, KEEP_MAX_BYTES = 64 * 1024 };

enum keep_kind { KEEP_BOOL, KEEP_INT, KEEP_TEXT, KEEP_CHOICE };

struct keep {
    struct keep *next;
    sw_io *io;
    enum keep_kind kind;
    /* Copies: under swan run --watch the app's own strings are unloaded. */
    char *name;
    char **choices;
    void *value;
    int min, max;    /* of an int, or the index of a choice */
    size_t capacity; /* of text */
    /* As loaded or last seen. */
    int number;
    char *text;
    bool changed; /* since it was saved */
};

/* Where the settings are, worked out when the first one is added. */
struct keep_file {
    char path[PATH_MAX]; /* empty to neither read nor write */
    bool read_only;
    bool say; /* that it is used, for an app in development */
};
static struct keep_file keep_file;

/* For what the loop only calls through a pointer. In swan-all.c GCC can tell
 * which function that must be, and would call it directly, so every app linked
 * it. */
#if defined(__GNUC__) && !defined(__clang__)
#define KEEP_OPTIONAL __attribute__((noipa))
#else
#define KEEP_OPTIONAL
#endif

/* The loop to save on exit(), which is how apps quit. */
static struct io_loop *keep_loop;
static pid_t keep_pid;

static void keep_misuse(const char *call, const char *fmt, ...)
    __attribute__((format(printf, 2, 3), noreturn));
static void keep_misuse(const char *call, const char *fmt, ...) {
    va_list args;

    fprintf(stderr, "swan: %s: ", call);
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    fputc('\n', stderr);
    abort();
}

/* Trouble with the file is reported once, and never stops the app. */
static void keep_warn(const char *path, const char *why) {
    static bool warned;

    if (!warned) {
        fprintf(stderr, "swan: can't keep settings in %s: %s\n", path, why);
    }
    warned = true;
}

/* Which file. */

static bool keep_path(char *out, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));
/* False, and an empty path, if it is too long. */
static bool keep_path(char *out, const char *fmt, ...) {
    va_list args;

    va_start(args, fmt);
    int len = vsnprintf(out, PATH_MAX, fmt, args);
    va_end(args);
    if (len > 0 && len < PATH_MAX) {
        return true;
    }
    *out = 0;
    return false;
}

/* Is the folder a swan project, as the swan command recognises one? */
static bool keep_in_project(const char *dir) {
    static const char *const marks[] = { ".swan-version", ".swan-local" };
    char path[PATH_MAX];

    for (int i = 0; i < 2; i++) {
        if (keep_path(path, "%s/%s", dir, marks[i]) &&
            access(path, F_OK) == 0) {
            return true;
        }
    }
    return false;
}

/* The project that the executable is in, at its top or in .build, where swan
 * run puts it. */
static bool keep_find_project(char *dir) {
    ssize_t len = readlink("/proc/self/exe", dir, PATH_MAX - 1);
    char *slash;

    if (len <= 0) {
        return false;
    }
    dir[len] = 0;
    slash = strrchr(dir, '/');
    if (!slash) {
        return false;
    }
    *slash = 0;
    if (keep_in_project(dir)) {
        return true;
    }
    slash = strrchr(dir, '/');
    if (!slash || strcmp(slash, "/.build") != 0) {
        return false;
    }
    *slash = 0;
    return keep_in_project(dir);
}

static void keep_find(struct keep_file *file) {
    const char *shot = getenv("SWAN_SHOT");
    const char *given = getenv("SWAN_PREFS_FILE");
    const char *config = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
    const char *name = program_invocation_short_name;
    char dir[PATH_MAX];

    *file = (struct keep_file){ .read_only = shot && *shot };
    if (given) {
        /* The app may change its working folder before it saves. */
        if (*given == '/') {
            keep_path(file->path, "%s", given);
        } else if (*given && getcwd(dir, sizeof dir)) {
            keep_path(file->path, "%s/%s", dir, given);
        }
        file->say = true;
        return;
    }
    /* Screenshots must not depend on the machine. */
    if (file->read_only || !name || !*name) {
        return;
    }
    if (keep_find_project(dir)) {
        keep_path(file->path, "%s/.build/%s.prefs.toml", dir, name);
        file->say = true;
    } else if (config && *config == '/') {
        keep_path(file->path, "%s/%s/%s.toml", config, name, name);
    } else if (home && *home == '/') {
        keep_path(file->path, "%s/.config/%s/%s.toml", home, name, name);
    }
}

/* Reading. */

enum keep_status {
    KEEP_READ,
    KEEP_MISSING,
    KEEP_UNREADABLE, /* errno says why */
    KEEP_BROKEN,     /* it isn't settings at all */
};

/* The whole file as a string to free, or NULL unless the status is KEEP_READ.
 */
static enum keep_status keep_read(const char *path, char **text, mode_t *mode) {
    struct stat st;
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);

    *text = NULL;
    if (fd < 0) {
        return errno == ENOENT ? KEEP_MISSING : KEEP_UNREADABLE;
    }
    if (fstat(fd, &st) < 0 || !S_ISREG(st.st_mode)) {
        close(fd);
        errno = EINVAL;
        return KEEP_UNREADABLE;
    }
    *mode = st.st_mode & 0777;
    char *bytes = malloc(KEEP_MAX_BYTES + 2);
    size_t len = 0;
    ssize_t n = -1;
    while (bytes && len <= KEEP_MAX_BYTES &&
           (n = read(fd, bytes + len, KEEP_MAX_BYTES + 1 - len)) != 0) {
        if (n > 0) {
            len += (size_t)n;
        } else if (errno != EINTR) {
            break;
        }
    }
    int error = bytes ? errno : ENOMEM;
    close(fd);
    if (!bytes || n < 0) {
        free(bytes);
        errno = error;
        return KEEP_UNREADABLE;
    }
    if (len > KEEP_MAX_BYTES || memchr(bytes, 0, len)) {
        free(bytes);
        return KEEP_BROKEN;
    }
    bytes[len] = 0;
    *text = bytes;
    return KEEP_READ;
}

static bool keep_name_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '-';
}

struct keep_line {
    const char *start, *next; /* next is after its newline */
    const char *name, *value; /* NULL if it isn't name = value */
    size_t name_len;
};

static const char *keep_skip(const char *s) {
    return s + strspn(s, " \t");
}

/* Is there nothing but a comment before the end of the line? */
static bool keep_ends(const char *s) {
    s += strspn(s, " \t\r");
    return !*s || *s == '\n' || *s == '#';
}

/* The line at *at, which moves on. False at the end, or at a [table], where
 * swan's part of the file ends. */
static bool keep_next(const char **at, struct keep_line *line) {
    const char *s = keep_skip(*at);

    if (!**at || *s == '[') {
        return false;
    }
    const char *end = strchrnul(s, '\n');
    *line = (struct keep_line){ .start = *at, .next = *end ? end + 1 : end };
    *at = line->next;
    const char *name = s;
    while (keep_name_char(*s)) {
        s++;
    }
    size_t len = (size_t)(s - name);
    s = keep_skip(s);
    if (len && *s == '=') {
        line->name = name;
        line->name_len = len;
        line->value = keep_skip(s + 1);
    }
    return true;
}

static bool keep_is(const struct keep_line *line, const char *name) {
    return line->name && strlen(name) == line->name_len &&
           !memcmp(line->name, name, line->name_len);
}

/* Where a value ends, so that a comment after it can stay. Anything that swan
 * doesn't write, such as a list, goes on to the end of the line. */
static const char *keep_value_end(const char *value) {
    const char *s = value, *end = strchrnul(value, '\n');

    /* Of a line break only: one in the middle is part of the value. */
    if (end > value && end[-1] == '\r') {
        end--;
    }
    if (*s == '"' || *s == '\'') {
        char quote = *s++;
        while (s < end && *s != quote) {
            s += quote == '"' && *s == '\\' && s + 1 < end ? 2 : 1;
        }
        s += s < end;
    } else {
        while (keep_name_char(*s) || *s == '+' || *s == '.') {
            s++;
        }
    }
    return keep_ends(s) ? s : end;
}

/* The character's length in bytes, or 0 if s isn't UTF-8. */
static int keep_utf8(const char *text) {
    const unsigned char *s = (const unsigned char *)text;
    int len = s[0] < 0x80   ? 1
              : s[0] < 0xc2 ? 0
              : s[0] < 0xe0 ? 2
              : s[0] < 0xf0 ? 3
              : s[0] < 0xf5 ? 4
                            : 0;

    for (int i = 1; i < len; i++) {
        if ((s[i] & 0xc0) != 0x80) {
            return 0;
        }
    }
    if ((s[0] == 0xe0 && s[1] < 0xa0) || (s[0] == 0xed && s[1] > 0x9f) ||
        (s[0] == 0xf0 && s[1] < 0x90) || (s[0] == 0xf4 && s[1] > 0x8f)) {
        return 0;
    }
    return len;
}

static bool keep_is_utf8(const char *s) {
    while (*s) {
        int len = keep_utf8(s);
        if (!len) {
            return false;
        }
        s += len;
    }
    return true;
}

static char *keep_put_utf8(char *out, unsigned long c) {
    if (c < 0x80) {
        *out++ = (char)c;
    } else if (c < 0x800) {
        *out++ = (char)(0xc0 | c >> 6);
        *out++ = (char)(0x80 | (c & 0x3f));
    } else if (c < 0x10000) {
        *out++ = (char)(0xe0 | c >> 12);
        *out++ = (char)(0x80 | (c >> 6 & 0x3f));
        *out++ = (char)(0x80 | (c & 0x3f));
    } else {
        *out++ = (char)(0xf0 | c >> 18);
        *out++ = (char)(0x80 | (c >> 12 & 0x3f));
        *out++ = (char)(0x80 | (c >> 6 & 0x3f));
        *out++ = (char)(0x80 | (c & 0x3f));
    }
    return out;
}

/* A quoted string as text to free, or NULL if it isn't one. */
static char *keep_unquote(const char *s) {
    static const char from[] = "btnfr\"\\", to[] = "\b\t\n\f\r\"\\";
    char quote = *s;

    if (quote != '"' && quote != '\'') {
        return NULL;
    }
    /* No escape is longer than it was. */
    char *text = malloc(strcspn(s, "\n") + 1), *out = text;
    if (!text) {
        return NULL;
    }
    for (s++; *s != quote; s++) {
        if (!*s || *s == '\n') {
            goto bad;
        }
        if (*s != '\\' || quote == '\'') {
            *out++ = *s;
            continue;
        }
        s++;
        const char *found = *s ? strchr(from, *s) : NULL;
        if (found) {
            *out++ = to[found - from];
            continue;
        }
        size_t digits = *s == 'u' ? 4 : *s == 'U' ? 8 : 0;
        char hex[9] = "";
        if (!digits || strspn(s + 1, "0123456789abcdefABCDEF") < digits) {
            goto bad;
        }
        memcpy(hex, s + 1, digits);
        unsigned long c = strtoul(hex, NULL, 16);
        if (!c || c > 0x10ffff || (c >= 0xd800 && c < 0xe000)) {
            goto bad;
        }
        out = keep_put_utf8(out, c);
        s += digits;
    }
    *out = 0;
    if (keep_ends(s + 1) && keep_is_utf8(text)) {
        return text;
    }
bad:
    free(text);
    return NULL;
}

/* Take the saved value if it fits. */
static bool keep_parse(struct keep *k, const char *s) {
    if (k->kind == KEEP_BOOL) {
        bool on = !strncmp(s, "true", 4);
        if ((!on && strncmp(s, "false", 5) != 0) ||
            !keep_ends(s + (on ? 4 : 5))) {
            return false;
        }
        *(bool *)k->value = on;
        return true;
    }
    if (k->kind == KEEP_INT) {
        char *end;
        /* strtol would go on to the next line to find one. */
        if (strspn(s, "+-0123456789") == 0) {
            return false;
        }
        errno = 0;
        long n = strtol(s, &end, 10);
        if (end == s || errno || !keep_ends(end) || n < k->min || n > k->max) {
            return false;
        }
        *(int *)k->value = (int)n;
        return true;
    }
    char *text = keep_unquote(s);
    bool fits = false;
    if (text && k->kind == KEEP_TEXT) {
        fits = strlen(text) < k->capacity;
        if (fits) {
            strcpy(k->value, text);
        }
    } else if (text) {
        for (int i = 0; i <= k->max && !fits; i++) {
            fits = !strcmp(text, k->choices[i]);
            if (fits) {
                *(int *)k->value = i;
            }
        }
    }
    free(text);
    return fits;
}

static void keep_load(struct keep *k) {
    static bool said;
    char *text;
    mode_t mode;

    if (!keep_file.path[0]) {
        return;
    }
    switch (keep_read(keep_file.path, &text, &mode)) {
    case KEEP_MISSING:
        return;
    case KEEP_UNREADABLE:
        keep_warn(keep_file.path, strerror(errno));
        return;
    case KEEP_BROKEN:
        keep_warn(keep_file.path, "it isn't a settings file");
        return;
    case KEEP_READ:
        break;
    }
    if (keep_file.say && !said && *text) {
        said = true;
        /* The user's own file may be named for once: don't suggest
         * deleting that. */
        const char *end = strstr(keep_file.path, ".prefs.toml");
        fprintf(stderr, "swan: using saved settings from %s%s\n",
                keep_file.path, end ? " (delete it to start afresh)" : "");
    }
    const char *at = text, *value = NULL;
    struct keep_line line;
    while (keep_next(&at, &line)) {
        if (keep_is(&line, k->name)) {
            value = line.value;
        }
    }
    if (value && !keep_parse(k, value)) {
        fprintf(
            stderr,
            "swan: %s: %s has a value that doesn't fit; using the default\n",
            keep_file.path, k->name);
    }
    free(text);
}

/* Writing. */

static void keep_quote(FILE *f, const char *s) {
    fputc('"', f);
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') {
            fprintf(f, "\\%c", c);
        } else if (c == '\n') {
            fputs("\\n", f);
        } else if (c == '\t') {
            fputs("\\t", f);
        } else if (c < 0x20 || c == 0x7f) {
            fprintf(f, "\\u%04x", c);
        } else {
            fputc(c, f);
        }
    }
    fputc('"', f);
}

static void keep_print(FILE *f, const struct keep *k) {
    switch (k->kind) {
    case KEEP_BOOL:
        fputs(k->number ? "true" : "false", f);
        break;
    case KEEP_INT:
        fprintf(f, "%d", k->number);
        break;
    case KEEP_TEXT:
        keep_quote(f, k->text);
        break;
    case KEEP_CHOICE:
        keep_quote(f, k->choices[k->number]);
        break;
    }
}

/* The changed value that a line holds, or NULL. */
static struct keep *keep_changed(struct io_loop *loop,
                                 const struct keep_line *line) {
    for (struct keep *k = loop->keeps; k; k = k->next) {
        if (k->changed && keep_is(line, k->name)) {
            return k;
        }
    }
    return NULL;
}

/* The file with the changed values in place of the old ones. */
static void keep_merge(struct io_loop *loop, FILE *f, const char *text) {
    const char *at = text, *end;
    struct keep_line line, later;

    while (keep_next(&at, &line)) {
    }
    /* New lines go above the first table and its comments. */
    end = at;
    if (*end) {
        const char *last = text;
        at = text;
        while (keep_next(&at, &line)) {
            const char *s = line.start;
            s += strspn(s, " \t\r");
            if (*s && *s != '\n' && *s != '#') {
                last = line.next;
            }
        }
        end = last;
    }
    at = text;
    while (at < end && keep_next(&at, &line)) {
        struct keep *k = keep_changed(loop, &line);
        size_t len = (size_t)(line.next - line.start);
        if (!k) {
            fwrite(line.start, 1, len, f);
            continue;
        }
        /* The last of several is the one that counts. */
        const char *rest = at;
        bool again = false;
        while (!again && keep_next(&rest, &later)) {
            again = keep_is(&later, k->name);
        }
        if (again) {
            continue;
        }
        fwrite(line.start, 1, (size_t)(line.value - line.start), f);
        keep_print(f, k);
        const char *tail = keep_value_end(line.value);
        fwrite(tail, 1, (size_t)(line.next - tail), f);
    }
    if (end > text && end[-1] != '\n') {
        fputc('\n', f);
    }
    for (struct keep *k = loop->keeps; k; k = k->next) {
        bool there = false;
        at = text;
        while (!there && keep_next(&at, &line)) {
            there = keep_is(&line, k->name);
        }
        if (k->changed && !there) {
            fprintf(f, "%s = ", k->name);
            keep_print(f, k);
            fputc('\n', f);
        }
    }
    fputs(end, f);
}

/* Make the folders that path is in, for the user only as XDG asks. */
static bool keep_make_folder(const char *path) {
    char dir[PATH_MAX];

    strcpy(dir, path);
    for (char *slash = strchr(dir + 1, '/'); slash;
         slash = strchr(slash + 1, '/')) {
        *slash = 0;
        if (mkdir(dir, 0700) < 0 && errno != EEXIST) {
            return false;
        }
        *slash = '/';
    }
    return true;
}

/* Replace the file in one step, so a reader sees the old one or the new. */
static bool keep_replace(const char *path, const char *text, size_t len,
                         mode_t mode) {
    char spare[PATH_MAX];

    if (!keep_path(spare, "%s.XXXXXX", path)) {
        errno = ENAMETOOLONG;
        return false;
    }
    int fd = mkostemp(spare, O_CLOEXEC);
    if (fd < 0) {
        return false;
    }
    bool ok = fchmod(fd, mode) == 0;
    while (ok && len) {
        ssize_t n = write(fd, text, len);
        if (n > 0) {
            text += n;
            len -= (size_t)n;
        } else if (n == 0 || errno != EINTR) {
            ok = false;
        }
    }
    if (close(fd) < 0) {
        ok = false;
    }
    if (ok && rename(spare, path) == 0) {
        return true;
    }
    int error = errno;
    unlink(spare);
    errno = error;
    return false;
}

/* With the folder locked. NULL, or what went wrong. */
static const char *keep_write(struct io_loop *loop, const char *path) {
    mode_t mode = 0600;
    char *text, *merged = NULL, bad[PATH_MAX];
    size_t len = 0;
    const char *why = NULL;

    switch (keep_read(path, &text, &mode)) {
    case KEEP_UNREADABLE:
        return strerror(errno); /* writing would lose what is in it */
    case KEEP_BROKEN:
        if (!keep_path(bad, "%s.bad", path) || rename(path, bad) < 0) {
            return strerror(errno);
        }
        break;
    default:
        break;
    }
    FILE *f = open_memstream(&merged, &len);
    if (f) {
        keep_merge(loop, f, text ? text : "");
    }
    if (!f || fclose(f) != 0) {
        why = "out of memory";
    } else if (len > KEEP_MAX_BYTES) {
        why = "there is too much to save";
    } else if ((!text || strcmp(text, merged) != 0) &&
               !keep_replace(path, merged, len, mode)) {
        why = strerror(errno);
    }
    free(merged);
    free(text);
    return why;
}

/* last: there is no later time to try, so don't give way to another window. */
static void keep_save(struct io_loop *loop, bool last) {
    char path[PATH_MAX], dir[PATH_MAX];
    bool changed = false;

    loop->keep_at = 0;
    for (struct keep *k = loop->keeps; k; k = k->next) {
        changed |= k->changed;
    }
    if (!changed || !keep_file.path[0] || keep_file.read_only) {
        return;
    }
    if (!keep_make_folder(keep_file.path)) {
        keep_warn(keep_file.path, strerror(errno));
        return;
    }
    /* A link, as from a dotfiles repository, stays one. */
    if (!realpath(keep_file.path, path)) {
        strcpy(path, keep_file.path);
    }
    strcpy(dir, path);
    strrchr(dir, '/')[1] = 0;
    int lock = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (lock >= 0 && flock(lock, LOCK_EX | LOCK_NB) < 0 &&
        errno == EWOULDBLOCK && !last) {
        close(lock);
        loop->keep_at = io_now() + KEEP_DELAY;
        return;
    }
    const char *why = keep_write(loop, path);
    if (lock >= 0) {
        close(lock);
    }
    if (why) {
        /* Still marked as changed, so the next save tries again. */
        keep_warn(path, why);
        return;
    }
    for (struct keep *k = loop->keeps; k; k = k->next) {
        k->changed = false;
    }
}

/* Noticing changes. */

/* Copy the app's value if it is another one that can be saved. */
static bool keep_take(struct keep *k) {
    if (k->kind == KEEP_TEXT) {
        const char *text = k->value;
        if ((k->text && !strncmp(text, k->text, k->capacity)) ||
            !memchr(text, 0, k->capacity) || !keep_is_utf8(text)) {
            return false;
        }
        char *copy = strdup(text);
        if (!copy) {
            return false;
        }
        free(k->text);
        k->text = copy;
        return true;
    }
    int n = k->kind == KEEP_BOOL ? *(bool *)k->value : *(int *)k->value;
    if (n == k->number || n < k->min || n > k->max) {
        return false;
    }
    k->number = n;
    return true;
}

static void keep_look(struct io_loop *loop) {
    for (struct keep *k = loop->keeps; k; k = k->next) {
        if (keep_take(k)) {
            k->changed = true;
            if (!loop->keep_at) {
                loop->keep_at = io_now() + KEEP_DELAY;
            }
        }
    }
}

static KEEP_OPTIONAL void keep_check(struct io_loop *loop) {
    keep_look(loop);
    if (loop->keep_at && io_now() >= loop->keep_at) {
        keep_save(loop, false);
    }
}

static void keep_free(struct keep *k) {
    for (int i = 0; k->choices && i <= k->max; i++) {
        free(k->choices[i]);
    }
    free(k->choices);
    free(k->text);
    free(k->name);
    free(k);
}

/* Save, then forget the values of io, or all of them if it is NULL. */
static KEEP_OPTIONAL void keep_close(struct io_loop *loop, const sw_io *io) {
    struct keep *of = loop->keeps;
    while (of && io && of->io != io) {
        of = of->next;
    }
    if (!of) {
        return; /* most scopes keep nothing: don't write for them */
    }
    keep_look(loop);
    keep_save(loop, true);
    for (struct keep **at = &loop->keeps; *at;) {
        struct keep *k = *at;
        if (io && k->io != io) {
            at = &k->next;
            continue;
        }
        *at = k->next;
        keep_free(k);
    }
    if (!loop->keeps && keep_loop == loop) {
        keep_loop = NULL;
    }
}

static void keep_exit(void) {
    /* Not in a child that the app forked. */
    if (keep_loop && keep_pid == getpid()) {
        keep_look(keep_loop);
        keep_save(keep_loop, true);
    }
}

/* The public calls. */

static struct keep *keep_new(const char *call, sw_io *io, const char *name,
                             enum keep_kind kind, void *value) {
    static bool exits;

    if (!io || !name || !value) {
        keep_misuse(call, "%s is NULL",
                    !io     ? "io"
                    : !name ? "the name"
                            : "the value");
    }
    size_t len = 0;
    while (keep_name_char(name[len])) {
        len++;
    }
    if (!len || name[len]) {
        keep_misuse(
            call, "\"%s\" can't be a name; use letters, digits, _ and -", name);
    }
    struct io_loop *loop = io->loop;
    struct keep **end = &loop->keeps;
    for (; *end; end = &(*end)->next) {
        if (!strcmp((*end)->name, name)) {
            keep_misuse(call, "\"%s\" is kept already", name);
        }
    }
    if (!loop->keeps) {
        keep_find(&keep_file);
        loop->keep_check = keep_check;
        loop->keep_close = keep_close;
        keep_loop = loop;
        keep_pid = getpid();
        if (!exits) {
            exits = atexit(keep_exit) == 0;
        }
    }
    struct keep *k = calloc(1, sizeof *k);
    if (!k || !(k->name = strdup(name))) {
        keep_misuse(call, "out of memory");
    }
    k->io = io;
    k->kind = kind;
    k->value = value;
    *end = k;
    return k;
}

/* Load it, and remember what it is now, so that only a change is saved. */
static void keep_add(struct keep *k) {
    keep_load(k);
    keep_take(k);
}

void sw_io_keep_bool(sw_io *io, const char *name, bool *value) {
    struct keep *k = keep_new("sw_io_keep_bool", io, name, KEEP_BOOL, value);

    k->max = 1;
    keep_add(k);
}

void sw_io_keep_int(sw_io *io, const char *name, int *value, int min, int max) {
    struct keep *k = keep_new("sw_io_keep_int", io, name, KEEP_INT, value);

    if (*value < min || *value > max) {
        keep_misuse("sw_io_keep_int", "\"%s\" is %d, which isn't from %d to %d",
                    name, *value, min, max);
    }
    k->min = min;
    k->max = max;
    k->number = *value;
    keep_add(k);
}

void sw_io_keep_text(sw_io *io, const char *name, char *text, size_t capacity) {
    struct keep *k = keep_new("sw_io_keep_text", io, name, KEEP_TEXT, text);

    if (!memchr(text, 0, capacity)) {
        keep_misuse("sw_io_keep_text", "\"%s\" has no NUL in its %zu bytes",
                    name, capacity);
    }
    k->capacity = capacity;
    keep_add(k);
}

void sw_io_keep_choice(sw_io *io, const char *name, const char *const *choices,
                       int count, int *current) {
    struct keep *k =
        keep_new("sw_io_keep_choice", io, name, KEEP_CHOICE, current);

    if (!choices || *current < 0 || *current >= count) {
        keep_misuse("sw_io_keep_choice",
                    "\"%s\" is choice %d of %d; they count from 0", name,
                    *current, count);
    }
    k->choices = calloc((size_t)count, sizeof *k->choices);
    for (int i = 0; i < count; i++) {
        if (!choices[i]) {
            keep_misuse("sw_io_keep_choice",
                        "\"%s\" has no text for choice %d of %d", name, i,
                        count);
        }
        if (!k->choices || !(k->choices[i] = strdup(choices[i]))) {
            keep_misuse("sw_io_keep_choice", "out of memory");
        }
    }
    k->max = count - 1;
    k->number = *current;
    keep_add(k);
}
