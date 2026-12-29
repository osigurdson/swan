/* A code editor: open files from a folder, with colours, line numbers and find.
 *
 *     editor [FOLDER or FILE] */
#define _GNU_SOURCE
#include "swan-icons.h"
#include "swan.h"
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum { MOST_FILES = 64, ROOM = 2 << 20, LARGEST = 16 << 20 };

/* What a language looks like. Words are between spaces. */
struct language {
    const char *name, *endings; /* of file names, also between spaces */
    const char *line_comment, *block_start, *block_end;
    const char *quotes, *keywords;
    bool preprocessor;
};

static const struct language languages[] = {
    { "C", " .c .h .cc .cpp .hpp ", "//", "/*", "*/", "\"'",
      " auto bool break case catch char class const constexpr continue "
      "default delete do double else enum extern false float for goto if "
      "inline int long namespace new nullptr private public return short "
      "signed sizeof static struct switch template this true typedef "
      "typename union unsigned using virtual void volatile while NULL "
      "size_t uint8_t uint16_t uint32_t uint64_t int32_t int64_t ",
      true },
    { "Python", " .py ", "#", NULL, NULL, "\"'",
      " False None True and as assert async await break class continue def "
      "del elif else except finally for from global if import in is lambda "
      "nonlocal not or pass raise return self try while with yield ",
      false },
    { "JavaScript", " .js .mjs .jsx .ts .tsx .json ", "//", "/*", "*/", "\"'`",
      " as async await break case catch class const continue default delete "
      "do else enum export extends false finally for from function if "
      "import in instanceof interface let new null of return static super "
      "switch this throw true try type typeof undefined var void while "
      "yield ",
      false },
    { "Rust", " .rs ", "//", "/*", "*/", "\"",
      " as async await bool break const continue crate dyn else enum extern "
      "f32 f64 false fn for i32 i64 if impl in let loop match mod move mut "
      "pub ref return self Self static str struct super trait true type u8 "
      "u32 u64 unsafe use usize where while ",
      false },
    { "Go", " .go ", "//", "/*", "*/", "\"'`",
      " bool break byte case chan const continue default defer else error "
      "fallthrough false for func go goto if import int interface map nil "
      "package range return select string struct switch true type var ",
      false },
    { "Shell", " .sh .bash Makefile .mk ", "#", NULL, NULL, "\"'",
      " case do done elif else endif esac exit export fi for function if "
      "ifdef ifeq ifneq in include local return set then until while ",
      false },
    { "CSS", " .css ", NULL, "/*", "*/", "\"'", " ", false },
    { "Text", " ", NULL, NULL, NULL, "", " ", false },
};

struct piece {
    size_t from, to;
    sw_color color;
};

struct file {
    uint64_t id; /* never used again, for sw_key */
    char path[PATH_MAX];
    const struct language *language;
    char *text, *saved; /* saved: as on disk, to know what changed */
    size_t capacity, saved_capacity;
    bool changed, windows; /* windows: its lines end in \r\n */
    bool clash;            /* it changed on disk too, and we said so */
    struct timespec modified;
    struct piece *pieces;
    int count, room;
    char *numbers; /* the lines, one a line */
    int lines;
};

struct entry {
    char name[NAME_MAX + 1];
    bool folder;
};

struct state {
    char folder[PATH_MAX];
    struct timespec folder_modified;
    struct entry *entries;
    int entry_count;
    struct file *files[MOST_FILES];
    int file_count, current; /* current: -1 for none */
    uint64_t next_id;
    bool arrived;        /* another file is shown: focus it */
    bool list_set, list; /* Ctrl+B decides, or else the width does */
    bool finding, find_opened, not_found;
    char find[128], message[256];
    bool failed; /* the message is bad news */
};

static void say(struct state *s, bool failed, const char *what,
                const char *name) {
    const char *base = strrchr(name, '/');
    base = base && base[1] ? base + 1 : name;
    snprintf(s->message, sizeof s->message, "%s %.120s", what, base);
    if (failed && errno) {
        size_t n = strlen(s->message);
        snprintf(s->message + n, sizeof s->message - n, ": %s",
                 strerror(errno));
    }
    s->failed = failed;
}

static void *must(void *memory) {
    if (!memory) {
        fprintf(stderr, "editor: out of memory\n");
        abort();
    }
    return memory;
}

/* Is the word between spaces in the list? */
static bool listed(const char *list, const char *word, size_t len) {
    char spaced[24] = " ";

    if (!len || len > sizeof spaced - 3)
        return false;
    memcpy(spaced + 1, word, len);
    spaced[len + 1] = ' ';
    return strstr(list, spaced) != NULL;
}

static const struct language *language_of(const char *path) {
    const char *name = strrchr(path, '/');
    name = name ? name + 1 : path;
    const char *dot = strrchr(name, '.');
    const char *end = dot ? dot : name;
    const struct language *l = languages;
    while (l->endings[1] && !listed(l->endings, end, strlen(end)))
        l++;
    return l;
}

/* Colours. */

static bool letter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
           (unsigned char)c >= 0x80;
}

static bool digit(char c) {
    return c >= '0' && c <= '9';
}

static bool starts(const char *p, const char *with) {
    return with && !strncmp(p, with, strlen(with));
}

static const char *end_of_string(const char *p, bool python) {
    char quote = *p;
    if (python && p[1] == quote && p[2] == quote) {
        const char ends[] = { quote, quote, quote, 0 };
        const char *end = strstr(p + 3, ends);
        return end ? end + 3 : p + strlen(p);
    }
    for (p++; *p && *p != quote; p++) {
        if (*p == '\n' && quote != '`')
            return p; /* not closed: don't colour the rest */
        if (*p == '\\' && p[1])
            p++;
    }
    return *p ? p + 1 : p;
}

static void find_pieces(struct file *f) {
    const struct language *l = f->language;
    bool line_start = true;

    f->count = 0;
    for (const char *p = f->text; *p;) {
        const char *from = p;
        int color = -1;
        if (starts(p, l->line_comment)) {
            p += strcspn(p, "\n");
            color = sw_c.muted;
        } else if (starts(p, l->block_start)) {
            const char *end = strstr(p + strlen(l->block_start), l->block_end);
            p = end ? end + strlen(l->block_end) : p + strlen(p);
            color = sw_c.muted;
        } else if (*p == '#' && l->preprocessor && line_start) {
            p++;
            p += strspn(p, " \t");
            while (letter(*p))
                p++;
            color = sw_c.secondary;
        } else if (strchr(l->quotes, *p)) {
            p = end_of_string(p, *l->line_comment == '#');
            color = sw_c.success;
        } else if (letter(*p)) {
            while (letter(*p) || digit(*p))
                p++;
            if (listed(l->keywords, from, (size_t)(p - from)))
                color = sw_c.primary;
            else if (*p == '(' && l->keywords[1])
                color = sw_c.info;
        } else if (digit(*p) && l->keywords[1]) {
            while (letter(*p) || digit(*p) || *p == '.')
                p++;
            color = sw_c.warning;
        } else {
            p++;
        }
        line_start =
            p[-1] == '\n' || (line_start && (p[-1] == ' ' || p[-1] == '\t'));
        if (color < 0)
            continue;
        if (f->count == f->room) {
            f->room = f->room ? f->room * 2 : 256;
            f->pieces =
                must(realloc(f->pieces, (size_t)f->room * sizeof *f->pieces));
        }
        f->pieces[f->count++] =
            (struct piece){ .from = (size_t)(from - f->text),
                            .to = (size_t)(p - f->text),
                            .color = (sw_color)color };
    }
}

static void count_lines(struct file *f) {
    int lines = 1;

    for (const char *p = f->text; (p = strchr(p, '\n')); p++)
        lines++;
    if (lines == f->lines)
        return;
    f->lines = lines;
    f->numbers = must(realloc(f->numbers, (size_t)lines * 12 + 1));
    char *out = f->numbers;
    for (int i = 1; i <= lines; i++)
        out += sprintf(out, i < lines ? "%d\n" : "%d", i);
}

/* After any change to the text. */
static void refresh(struct file *f) {
    size_t len = strlen(f->text);

    /* Always leave room for a paste. */
    if (f->capacity < len + ROOM) {
        f->capacity = len + 2 * (size_t)ROOM;
        f->text = must(realloc(f->text, f->capacity));
    }
    f->changed = !f->saved || strcmp(f->text, f->saved) != 0;
    find_pieces(f);
    count_lines(f);
}

static void keep_saved(struct file *f) {
    free(f->saved);
    f->saved = must(strdup(f->text));
    f->changed = f->clash = false;
}

/* Files. */

static bool newer(struct timespec a, struct timespec b) {
    return a.tv_sec != b.tv_sec || a.tv_nsec != b.tv_nsec;
}

/* The text of a file, or NULL, with errno 0 if it isn't text. */
static char *read_text(const char *path, struct stat *st, bool *windows) {
    FILE *in = fopen(path, "rb");
    if (!in)
        return NULL;
    errno = 0;
    if (fstat(fileno(in), st) || !S_ISREG(st->st_mode) ||
        st->st_size > LARGEST) {
        fclose(in);
        return NULL;
    }
    size_t size = (size_t)st->st_size;
    char *text = must(malloc(size + 1));
    size_t n = fread(text, 1, size, in);
    bool bad = ferror(in) || memchr(text, 0, n);
    fclose(in);
    if (bad) {
        free(text);
        return NULL;
    }
    text[n] = 0;
    /* Only if every line ends so, or saving would change the others. */
    char *out = text;
    size_t returns = 0, lines = 0;
    for (const char *p = text; *p; p++) {
        lines += *p == '\n';
        returns += *p == '\r' && p[1] == '\n';
    }
    *windows = lines && returns == lines;
    for (const char *p = text; *windows && *p; p++)
        if (*p != '\r' || p[1] != '\n')
            *out++ = *p;
    if (*windows)
        *out = 0;
    return text;
}

static void free_file(struct file *f) {
    free(f->text);
    free(f->saved);
    free(f->pieces);
    free(f->numbers);
    free(f);
}

static void show(struct state *s, int file) {
    s->current = file;
    s->arrived = true;
    s->message[0] = 0;
}

static void open_file(struct state *s, const char *path) {
    for (int i = 0; i < s->file_count; i++) {
        if (!strcmp(s->files[i]->path, path)) {
            show(s, i);
            return;
        }
    }
    if (s->file_count == MOST_FILES) {
        errno = 0;
        say(s, true, "Close a file first, then open", path);
        return;
    }
    struct file *f = must(calloc(1, sizeof *f));
    struct stat st = { 0 };
    f->text = read_text(path, &st, &f->windows);
    bool new = !f->text && errno == ENOENT;
    if (!f->text && !new) {
        say(s, true, errno ? "Can't open" : "Not a text file:", path);
        free_file(f);
        return;
    }
    if (new)
        f->text = must(strdup(""));
    snprintf(f->path, sizeof f->path, "%s", path);
    f->id = ++s->next_id;
    f->language = language_of(path);
    f->modified = st.st_mtim;
    keep_saved(f);
    refresh(f);
    s->files[s->file_count] = f;
    show(s, s->file_count++);
    if (new)
        say(s, false, "New file", path);
}

/* The new text goes beside the file first, so that a full disk or a crash
 * can't leave half of it. */
static bool write_text(const struct file *f, const char *path, mode_t mode) {
    char temp[PATH_MAX + 8];
    snprintf(temp, sizeof temp, "%s.XXXXXX", path);
    int fd = mkstemp(temp);
    if (fd < 0)
        return false;
    FILE *out = fdopen(fd, "wb");
    bool ok = out != NULL;
    for (const char *p = f->text; ok && *p; p++) {
        if (*p == '\n' && f->windows)
            ok = putc('\r', out) != EOF;
        ok = ok && putc(*p, out) != EOF;
    }
    ok = ok && !fflush(out) && !fchmod(fd, mode) && !fsync(fd);
    int error = errno;
    if (out)
        ok = !fclose(out) && ok;
    ok = ok && !rename(temp, path);
    if (!ok) {
        error = error ? error : errno;
        remove(temp);
        errno = error;
    }
    return ok;
}

static void save(struct state *s, struct file *f) {
    struct stat st = { .st_mode = 0644 };
    char path[PATH_MAX];

    /* Through a link, to the file it points at. */
    if (!realpath(f->path, path))
        snprintf(path, sizeof path, "%s", f->path);
    bool there = !stat(path, &st);
    if (there && newer(st.st_mtim, f->modified) && !f->clash) {
        f->clash = true;
        errno = 0;
        say(s, true, "Changed on disk. Ctrl+S again to replace", path);
        return;
    }
    errno = 0;
    if (!write_text(f, path, st.st_mode & 07777)) {
        say(s, true, "Can't save", path);
        return;
    }
    if (!stat(path, &st))
        f->modified = st.st_mtim;
    keep_saved(f);
    say(s, false, "Saved", path);
}

static void close_file(struct state *s, int i) {
    struct file *f = s->files[i];

    if (f->changed) {
        errno = 0;
        show(s, i);
        say(s, true, "Save or undo the changes first:", f->path);
        return;
    }
    free_file(f);
    s->file_count--;
    memmove(s->files + i, s->files + i + 1,
            (size_t)(s->file_count - i) * sizeof *s->files);
    if (s->current > i || s->current == s->file_count)
        s->current--;
    s->arrived = true;
}

static int by_name(const void *a, const void *b) {
    const struct entry *x = a, *y = b;
    return x->folder != y->folder ? y->folder - x->folder
                                  : strcasecmp(x->name, y->name);
}

static void read_folder(struct state *s, const char *path) {
    DIR *dir = opendir(path);
    struct stat st;

    if (!dir) {
        say(s, true, "Can't open", path);
        return;
    }
    if (path != s->folder)
        snprintf(s->folder, sizeof s->folder, "%s", path);
    if (!fstat(dirfd(dir), &st))
        s->folder_modified = st.st_mtim;
    s->entry_count = 0;
    int room = 0;
    free(s->entries);
    s->entries = NULL;
    for (const struct dirent *d; (d = readdir(dir));) {
        if (d->d_name[0] == '.' || fstatat(dirfd(dir), d->d_name, &st, 0))
            continue;
        if (s->entry_count == room) {
            room = room ? room * 2 : 64;
            s->entries =
                must(realloc(s->entries, (size_t)room * sizeof *s->entries));
        }
        struct entry *e = &s->entries[s->entry_count++];
        snprintf(e->name, sizeof e->name, "%s", d->d_name);
        e->folder = S_ISDIR(st.st_mode);
    }
    closedir(dir);
    if (s->entry_count)
        qsort(s->entries, (size_t)s->entry_count, sizeof *s->entries, by_name);
}

/* Take in what other programs change, unless it was edited here too. */
static bool tick(sw_io *io, void *data) {
    (void)io;
    struct state *s = data;
    struct stat st;
    bool changed = false;

    if (!stat(s->folder, &st) && newer(st.st_mtim, s->folder_modified)) {
        read_folder(s, s->folder);
        changed = true;
    }
    for (int i = 0; i < s->file_count; i++) {
        struct file *f = s->files[i];
        bool windows;
        if (f->changed || stat(f->path, &st) || !newer(st.st_mtim, f->modified))
            continue;
        char *text = read_text(f->path, &st, &windows);
        if (!text)
            continue;
        free(f->text);
        f->text = text;
        f->capacity = 0;
        f->windows = windows;
        f->modified = st.st_mtim;
        keep_saved(f);
        refresh(f);
        changed = true;
    }
    return changed;
}

/* The window. */

static void draw_files(sw_ui *ui, struct state *s) {
    int open = -1, shut = -1, entry = -1;
    bool up = false;

    for (int i = 0; i < s->file_count; i++) {
        const struct file *f = s->files[i];
        char name[NAME_MAX + 4];
        snprintf(name, sizeof name, "%s%s", f->changed ? "* " : "",
                 strrchr(f->path, '/') + 1);
        sw_key(ui, f->id) {
            sw_div(ui, sw_s.flex_row, sw_s.gap(0)) {
                if (sw_btn(ui, name, sw_s.sm, sw_s.flex_1, sw_s.text.left,
                           i == s->current ? sw_s.sm : sw_s.ghost))
                    open = i;
                if (sw_btn(ui, "", sw_s.sm, sw_s.ghost, sw_s.icon(swc_icon_x)))
                    shut = i;
            }
        }
    }
    if (s->file_count)
        sw_div(ui, sw_s.h(2)) {
        }

    const char *folder = strrchr(s->folder, '/');
    folder = folder && folder[1] ? folder + 1 : s->folder;
    sw_label(ui, folder, sw_s.font.bold, sw_s.text.sm, sw_s.text.muted,
             sw_s.truncate, sw_s.px(2));
    if (strcmp(s->folder, "/"))
        up = sw_btn(ui, "..", sw_s.sm, sw_s.ghost, sw_s.text.left,
                    sw_s.icon(swc_icon_corner_left_up));
    for (int i = 0; i < s->entry_count; i++) {
        const struct entry *e = &s->entries[i];
        if (sw_btn(ui, e->name, sw_s.sm, sw_s.ghost, sw_s.text.left,
                   sw_s.icon(e->folder ? swc_icon_folder : swc_icon_file)))
            entry = i;
    }

    /* Only now, as these change the lists. */
    char path[PATH_MAX + NAME_MAX + 2];
    if (open >= 0)
        show(s, open);
    if (shut >= 0)
        close_file(s, shut);
    if (up) {
        snprintf(path, sizeof path, "%s", s->folder);
        *strrchr(path, '/') = 0;
        read_folder(s, *path ? path : "/");
    } else if (entry >= 0) {
        snprintf(path, sizeof path, "%s/%s", s->folder[1] ? s->folder : "",
                 s->entries[entry].name);
        if (s->entries[entry].folder)
            read_folder(s, path);
        else
            open_file(s, path);
    }
}

/* The match after from, or before it; around the end if need be. */
static const char *search(const char *text, const char *what, size_t from,
                          bool back) {
    if (!*what)
        return NULL;
    if (!back) {
        const char *at = strcasestr(text + from, what);
        return at ? at : strcasestr(text, what);
    }
    const char *before = NULL, *last = NULL;
    for (const char *p = text; (p = strcasestr(p, what)); p++) {
        if (p < text + from)
            before = p;
        last = p;
    }
    return before ? before : last;
}

static void draw_text(sw_ui *ui, struct state *s, struct file *f, int jump,
                      sw_selection *sel) {
    /* The numbers and the text are both as tall as the file, and scroll
     * together in the div around them. */
    sw_div(ui, sw_s.flex_1, sw_s.overflow_y_auto, sw_s.bg.base_200) {
        sw_div(ui, sw_s.flex_row, sw_s.gap(0), sw_s.grow(1)) {
            sw_label(ui, f->numbers, sw_s.text.right, sw_s.text.muted,
                     sw_s.p_px(6));
            if (sw_textarea(ui, f->text, f->capacity, sw_s.flex_1, sw_s.ghost,
                            sw_s.field_sizing_content, sw_s.whitespace_nowrap,
                            sw_s.tab_size(4))) {
                refresh(f);
                s->message[0] = 0;
            }
            *sel = sw_input_selection(ui);
            if (s->arrived) {
                sw_input_select(ui, sel->start, sel->end);
                sw_input_focus(ui);
                s->arrived = false;
            }
            if (jump) {
                size_t from = jump == 2 ? sel->end : sel->start;
                const char *at = search(f->text, s->find, from, jump < 0);
                s->not_found = !at && *s->find;
                if (at) {
                    size_t start = (size_t)(at - f->text);
                    sw_input_select(ui, start, start + strlen(s->find));
                }
                *sel = sw_input_selection(ui);
            }
            for (int i = 0; i < f->count; i++)
                sw_highlight(ui, f->pieces[i].from, f->pieces[i].to,
                             f->pieces[i].color);
        }
    }
}

/* Which match to go to: 0 stay, 1 this one or the next, 2 next, -1 previous */
static int draw_find(sw_ui *ui, struct state *s) {
    int jump = 0;

    sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.px(2), sw_s.py(1)) {
        if (sw_input(ui, s->find, sizeof s->find, sw_s.flex_1, sw_s.sm))
            jump = 1;
        if (sw_input_submitted(ui))
            jump = 2;
        if (s->find_opened) {
            sw_input_focus(ui);
            sw_input_select(ui, 0, sizeof s->find);
            s->find_opened = false;
        }
        if (s->not_found && *s->find)
            sw_label(ui, "None", sw_s.text.sm, sw_s.text.error);
        if (sw_btn(ui, "", sw_s.sm, sw_s.ghost, sw_s.icon(swc_icon_chevron_up)))
            jump = -1;
        if (sw_btn(ui, "", sw_s.sm, sw_s.ghost,
                   sw_s.icon(swc_icon_chevron_down)))
            jump = 2;
        if (sw_btn(ui, "", sw_s.sm, sw_s.ghost, sw_s.icon(swc_icon_x))) {
            s->finding = false;
            s->arrived = true;
        }
    }
    return jump;
}

static void draw_status(sw_ui *ui, const struct state *s, const struct file *f,
                        sw_selection sel) {
    char where[64], path[PATH_MAX + 2];
    const char *home = getenv("HOME");
    size_t n = home ? strlen(home) : 0;
    int line = 1, column = 1;

    bool inside = n > 1 && !strncmp(f->path, home, n) && f->path[n] == '/';
    snprintf(path, sizeof path, "%s%s", inside ? "~" : "",
             f->path + (inside ? n : 0));

    for (size_t i = 0; i < sel.caret; i++) {
        if (f->text[i] == '\n') {
            line++;
            column = 1;
        } else if (((unsigned char)f->text[i] & 0xc0) != 0x80) {
            column++;
        }
    }
    snprintf(where, sizeof where, "Ln %d, Col %d", line, column);
    sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.gap(4), sw_s.px(3),
           sw_s.py(1)) {
        sw_label(ui, *s->message ? s->message : path, sw_s.text.sm,
                 sw_s.truncate, sw_s.flex_1,
                 s->failed && *s->message ? sw_s.text.error : sw_s.text.muted);
        sw_label(ui, where, sw_s.text.sm, sw_s.whitespace_nowrap);
        sw_label(ui, f->language->name, sw_s.text.sm, sw_s.whitespace_nowrap);
    }
}

static void draw(sw_ui *ui, void *data) {
    struct state *s = data;
    struct file *f = s->current >= 0 ? s->files[s->current] : NULL;
    int jump = 0;

    if (f && sw_shortcut(ui, "ctrl+s"))
        save(s, f);
    if (sw_shortcut(ui, "ctrl+w") && f)
        close_file(s, s->current);
    bool list = s->list_set ? s->list : sw_sm(ui) || !f;
    if (sw_shortcut(ui, "ctrl+b")) {
        s->list = list = !list;
        s->list_set = true;
    }
    if (sw_shortcut(ui, "ctrl+tab") && s->file_count)
        show(s, (s->current + 1) % s->file_count);
    if (sw_shortcut(ui, "ctrl+shift+tab") && s->file_count)
        show(s, (s->current + s->file_count - 1) % s->file_count);
    if (sw_shortcut(ui, "ctrl+f"))
        s->finding = s->find_opened = true;
    if (sw_shortcut(ui, "f3"))
        jump = 2;
    if (sw_shortcut(ui, "shift+f3"))
        jump = -1;
    if (sw_shortcut(ui, "escape")) {
        s->finding = false;
        s->arrived = true;
    }

    sw_div(ui, sw_s.flex_row, sw_s.flex_1) {
        if (list) {
            sw_div(ui, sw_s.w(48), sw_s.gap(0), sw_s.overflow_y_auto)
                draw_files(ui, s);
        }
        f = s->current >= 0 ? s->files[s->current] : NULL;
        sw_div(ui, sw_s.flex_1, sw_s.gap(0), sw_s.bg.base_200,
               sw_s.rounded.lg) {
            if (!f) {
                sw_div(ui, sw_s.flex_1, sw_s.items.center, sw_s.justify.center,
                       sw_s.p(4)) {
                    sw_label(ui, *s->message ? s->message : "Open a file");
                }
            } else {
                sw_selection sel = { 0 };
                if (s->finding) {
                    int found = draw_find(ui, s);
                    jump = found ? found : jump;
                }
                sw_key(ui, f->id)
                    draw_text(ui, s, f, jump, &sel);
                draw_status(ui, s, f, sel);
            }
        }
    }
}

static void start(sw_io *io, void *data) {
    (void)data;
    sw_every(io, 2000, tick);
}

int main(int argc, char **argv) {
    static struct state s = { .current = -1 };
    char path[PATH_MAX];
    const char *target = argc > 1 ? argv[1] : ".";
    struct stat st;

    if (!realpath(target, path)) {
        /* A new file, in a folder that is there. */
        char folder[PATH_MAX], real[PATH_MAX];
        snprintf(folder, sizeof folder, "%s", target);
        char *slash = strrchr(folder, '/');
        const char *name = slash ? strrchr(target, '/') + 1 : target;
        if (slash)
            slash[1] = 0;
        if (errno != ENOENT || !*name ||
            !realpath(slash ? folder : ".", real) ||
            snprintf(path, sizeof path, "%s/%s", real, name) >=
                (int)sizeof path) {
            perror(target);
            return 1;
        }
    }
    if (!stat(path, &st) && S_ISDIR(st.st_mode)) {
        read_folder(&s, path);
    } else {
        char *slash = strrchr(path, '/');
        open_file(&s, path);
        *slash = 0;
        read_folder(&s, *path ? path : "/");
    }

    sw_app app = {
        .name = "editor",
        .width = 900,
        .height = 600,
        .state = &s,
        .draw = draw,
        .start = start,
    };
    int result = sw_run(&app);

    /* Closing the window doesn't lose what wasn't saved. */
    for (int i = 0; i < s.file_count; i++) {
        struct file *f = s.files[i];
        char copy[PATH_MAX + 16];
        snprintf(copy, sizeof copy, "%s.unsaved", f->path);
        if (f->changed && write_text(f, copy, 0600))
            fprintf(stderr, "editor: kept your changes in %s\n", copy);
        else if (f->changed)
            perror(copy);
        free_file(f);
    }
    free(s.entries);
    return result;
}
