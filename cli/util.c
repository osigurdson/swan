/* Memory, text, files and messages. */
#include "cli.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Memory. */

struct block {
    struct block *before;
    _Alignas(max_align_t) char data[];
};
static struct block *blocks;

void *mem_new(size_t size) {
    struct block *block = calloc(1, sizeof *block + size);

    if (!block) {
        fputs("swan: out of memory\n", stderr);
        _exit(1);
    }
    block->before = blocks;
    blocks = block;
    return block->data;
}

void *mem_mark(void) {
    return blocks;
}

void mem_release(void *mark) {
    while (blocks && blocks != mark) {
        struct block *before = blocks->before;
        free(blocks);
        blocks = before;
    }
}

/* Text. */

static char *vfmt(const char *format, va_list args) {
    va_list again;

    va_copy(again, args);
    int len = vsnprintf(NULL, 0, format, again);
    va_end(again);
    char *s = mem_new((size_t)len + 1);
    vsnprintf(s, (size_t)len + 1, format, args);
    return s;
}

char *fmt(const char *format, ...) {
    va_list args;

    va_start(args, format);
    char *s = vfmt(format, args);
    va_end(args);
    return s;
}

char *text_copy(const char *s, size_t len) {
    char *copy = mem_new(len + 1);

    memcpy(copy, s, len);
    return copy;
}

bool starts(const char *s, const char *with) {
    return !strncmp(s, with, strlen(with));
}

bool ends(const char *s, const char *with) {
    size_t len = strlen(s), end = strlen(with);

    return len >= end && !strcmp(s + len - end, with);
}

char *no_space(const char *s) {
    char *copy = mem_new(strlen(s) + 1), *to = copy;

    for (; *s; s++) {
        if (!strchr(" \t\r\n", *s)) {
            *to++ = *s;
        }
    }
    return copy;
}

char *no_end(char *s) {
    size_t len = strlen(s);

    while (len && s[len - 1] == '\n') {
        s[--len] = 0;
    }
    return s;
}

const char *base_name(const char *path) {
    const char *slash = strrchr(path, '/');

    return slash ? slash + 1 : path;
}

char *dir_name(const char *path) {
    const char *slash = strrchr(path, '/');

    if (!slash) {
        return fmt(".");
    }
    while (slash > path && slash[-1] == '/') {
        slash--;
    }
    return slash == path ? fmt("/") : text_copy(path, (size_t)(slash - path));
}

char *next_line(const char **at) {
    if (!*at || !**at) {
        return NULL;
    }
    const char *start = *at, *end = strchr(start, '\n');
    *at = end ? end + 1 : NULL;
    return text_copy(start, end ? (size_t)(end - start) : strlen(start));
}

/* Lists. */

void add(struct list *list, const char *s) {
    if (list->count + 1 >= list->room) {
        int room = list->room ? 2 * list->room : 16;
        char **at = mem_new((size_t)room * sizeof *at);
        if (list->count) {
            memcpy(at, list->at, (size_t)list->count * sizeof *at);
        }
        list->at = at;
        list->room = room;
    }
    list->at[list->count++] = text_copy(s, strlen(s));
    list->at[list->count] = NULL;
}

void add_list(struct list *list, const struct list *more) {
    for (int i = 0; i < more->count; i++) {
        add(list, more->at[i]);
    }
}

void add_words(struct list *list, const char *s) {
    static const char space[] = " \t\n";

    if (!s) {
        return;
    }
    for (s += strspn(s, space); *s; s += strspn(s, space)) {
        size_t len = strcspn(s, space);
        add(list, text_copy(s, len));
        s += len;
    }
}

void add_each(struct list *list, ...) {
    va_list args;
    const char *s;

    va_start(args, list);
    while ((s = va_arg(args, const char *))) {
        add(list, s);
    }
    va_end(args);
}

char *join(const struct list *list, const char *between) {
    size_t len = 1;

    for (int i = 0; i < list->count; i++) {
        len += strlen(list->at[i]) + strlen(between);
    }
    char *all = mem_new(len), *to = all;
    for (int i = 0; i < list->count; i++) {
        to = stpcpy(to, i ? between : "");
        to = stpcpy(to, list->at[i]);
    }
    return all;
}

bool has(const struct list *list, const char *s) {
    for (int i = 0; i < list->count; i++) {
        if (!strcmp(list->at[i], s)) {
            return true;
        }
    }
    return false;
}

static int by_name(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

void sort(struct list *list) {
    if (list->count > 1) {
        qsort(list->at, (size_t)list->count, sizeof *list->at, by_name);
    }
}

/* Files. */

bool exists(const char *path) {
    struct stat st;

    return stat(path, &st) == 0;
}

bool is_file(const char *path) {
    struct stat st;

    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

bool is_dir(const char *path) {
    struct stat st;

    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

/* As test a -nt b: also if there is no b. */
bool newer(const char *a, const char *b) {
    struct stat x, y;

    if (stat(a, &x) < 0) {
        return false;
    }
    if (stat(b, &y) < 0) {
        return true;
    }
    return x.st_mtim.tv_sec != y.st_mtim.tv_sec
               ? x.st_mtim.tv_sec > y.st_mtim.tv_sec
               : x.st_mtim.tv_nsec > y.st_mtim.tv_nsec;
}

long file_size(const char *path) {
    struct stat st;

    return stat(path, &st) == 0 ? (long)st.st_size : -1;
}

char *read_file(const char *path, size_t *len) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    struct stat st;

    if (fd < 0) {
        return NULL;
    }
    if (fstat(fd, &st) < 0 || S_ISDIR(st.st_mode)) {
        close(fd);
        return NULL;
    }
    /* Its size is only a first guess: files in /proc say 0. */
    size_t room = (size_t)st.st_size + 1, used = 0;
    char *data = mem_new(room + 1);
    ssize_t n;
    while ((n = read(fd, data + used, room - used)) > 0 ||
           (n < 0 && errno == EINTR)) {
        used += n > 0 ? (size_t)n : 0;
        if (used == room) {
            char *more = mem_new(2 * room + 1);
            memcpy(more, data, used);
            data = more;
            room *= 2;
        }
    }
    close(fd);
    if (n < 0) {
        return NULL;
    }
    data[used] = 0;
    if (len) {
        *len = used;
    }
    return data;
}

bool file_has(const char *path, const char *text) {
    size_t len;
    const char *data = read_file(path, &len);

    return data && memmem(data, len, text, strlen(text));
}

bool same_files(const char *a, const char *b) {
    size_t x, y;

    if (file_size(a) != file_size(b)) {
        return false;
    }
    const char *one = read_file(a, &x), *other = read_file(b, &y);
    return one && other && x == y && !memcmp(one, other, x);
}

struct list names_in(const char *dir, const char *end) {
    struct list names = { 0 };
    DIR *d = opendir(dir);
    struct dirent *entry;

    while (d && (entry = readdir(d))) {
        if (entry->d_name[0] != '.' && ends(entry->d_name, end)) {
            add(&names, entry->d_name);
        }
    }
    if (d) {
        closedir(d);
    }
    sort(&names);
    return names;
}

void make_dirs(const char *path) {
    char *part = text_copy(path, strlen(path));

    for (char *at = part + 1;; at++) {
        if (*at && *at != '/') {
            continue;
        }
        char was = *at;
        *at = 0;
        int error = mkdir(part, 0777) < 0 ? errno : 0;
        if (error && !is_dir(part)) {
            die("can't make %s: %s", pretty(part), strerror(error));
        }
        *at = was;
        if (!was) {
            return;
        }
    }
}

static noreturn void cant_write(const char *path) {
    die("can't write %s: %s", pretty(path), strerror(errno));
}

static void write_all(const char *path, int how, const char *data, size_t len,
                      mode_t mode) {
    int fd = open(path, O_WRONLY | O_CREAT | O_CLOEXEC | how, mode);

    if (fd < 0) {
        cant_write(path);
    }
    while (len) {
        ssize_t n = write(fd, data, len);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n < 0) {
            int error = errno;
            close(fd);
            if (how == O_TRUNC) {
                unlink(path);
            }
            errno = error;
            cant_write(path);
        }
        data += n;
        len -= (size_t)n;
    }
    if (close(fd) < 0) {
        cant_write(path);
    }
}

void move_file(const char *from, const char *to) {
    if (rename(from, to) < 0) {
        int error = errno;
        unlink(from);
        errno = error;
        cant_write(to);
    }
}

/* A name of its own for each swan, as several can write the same file. */
static char *beside(const char *path) {
    const char *name = base_name(path);

    return fmt("%.*s.%s.%d.new", (int)(name - path), path, name, getpid());
}

void write_file(const char *path, const char *text) {
    char *temp = beside(path);

    write_all(temp, O_TRUNC, text, strlen(text), 0666);
    move_file(temp, path);
}

void append_file(const char *path, const char *text) {
    write_all(path, O_APPEND, text, strlen(text), 0666);
}

void copy_file(const char *from, const char *to) {
    size_t len;
    struct stat st;
    const char *data = read_file(from, &len);

    if (!data || stat(from, &st) < 0) {
        die("can't read %s: %s", pretty(from), strerror(errno));
    }
    char *temp = beside(to);
    /* An installed swan is read-only, and what is made from it is not. */
    write_all(temp, O_TRUNC, data, len, (st.st_mode & 0777) | S_IWUSR);
    move_file(temp, to);
}

void remove_tree(const char *path) {
    struct stat st;

    if (lstat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
        DIR *d = opendir(path);
        struct dirent *entry;
        while (d && (entry = readdir(d))) {
            if (strcmp(entry->d_name, ".") && strcmp(entry->d_name, "..")) {
                remove_tree(fmt("%s/%s", path, entry->d_name));
            }
        }
        if (d) {
            closedir(d);
        }
        rmdir(path);
    } else {
        unlink(path);
    }
}

/* Checksums: POSIX cksum, a CRC with the length after the data. */

uint32_t checksum(const char *data, size_t len) {
    static uint32_t table[256];
    uint32_t crc = 0;

    if (!table[1]) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i << 24;
            for (int bit = 0; bit < 8; bit++) {
                c = c << 1 ^ (c >> 31 ? 0x04c11db7 : 0);
            }
            table[i] = c;
        }
    }
    for (size_t i = 0; i < len; i++) {
        crc = crc << 8 ^ table[crc >> 24 ^ (unsigned char)data[i]];
    }
    for (; len; len >>= 8) {
        crc = crc << 8 ^ table[crc >> 24 ^ (len & 0xff)];
    }
    return ~crc;
}

char *checksum_line(const char *path) {
    size_t len;
    const char *data = read_file(path, &len);

    return data ? fmt("%u %zu %s", checksum(data, len), len, path) : NULL;
}

/* Messages. */

struct colors colors = { "", "", "", "", "", "" };

void colors_init(void) {
    if (isatty(STDERR_FILENO)) {
        colors = (struct colors){
            .dim = "\033[2m",
            .red = "\033[31m",
            .yellow = "\033[33m",
            .green = "\033[32m",
            .bold = "\033[1m",
            .reset = "\033[0m",
        };
    }
}

static char **collected;

/* Messages go into *text from here on, or to stderr again. */
void say_into(char **text) {
    collected = text;
    if (text) {
        *text = fmt("%s", "");
    }
}

/* In one write, so that swans side by side don't mix their lines. */
void show(const char *text) {
    size_t len = strlen(text);

    if (collected) {
        *collected = fmt("%s%s", *collected, text);
        return;
    }
    fflush(stdout);
    while (len) {
        ssize_t n = write(STDERR_FILENO, text, len);
        if (n < 0 && errno != EINTR) {
            return;
        }
        if (n > 0) {
            text += n;
            len -= (size_t)n;
        }
    }
}

#define MESSAGE(before, after)                                                 \
    va_list args;                                                              \
    va_start(args, format);                                                    \
    show(fmt("%s%s%s\n", before, vfmt(format, args), after));                  \
    va_end(args)

void say(const char *format, ...) {
    MESSAGE("", "");
}

void note(const char *format, ...) {
    MESSAGE(colors.dim, colors.reset);
}

void warn(const char *format, ...) {
    MESSAGE(fmt("%swarning:%s ", colors.yellow, colors.reset), "");
}

void error(const char *format, ...) {
    MESSAGE(fmt("%serror:%s ", colors.red, colors.reset), "");
}

noreturn void die(const char *format, ...) {
    MESSAGE(fmt("%serror:%s ", colors.red, colors.reset), "");
    quit(1);
}

const char *pretty(const char *path) {
    const char *home = getenv("HOME");
    size_t len = home ? strlen(home) : 0;

    if (home && !strncmp(path, home, len) && (!path[len] || path[len] == '/')) {
        return fmt("~%s", path + len);
    }
    return path;
}
