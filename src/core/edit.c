/* Events carry the identity that had focus when the key arrived. The app
 * supplies its buffer later, during draw, possibly in a different order. */
#include "ui.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static const struct hit *editable(const sw_ui *ui, uint64_t id) {
    for (int i = 0; id && i < ui->last_hit_count; i++)
        if (ui->last_hits[i].id == id && ui->last_hits[i].advance)
            return &ui->last_hits[i];
    return NULL;
}

bool ui_many_lines(const sw_ui *ui) {
    const struct hit *h = editable(ui, ui->focus);
    return h && h->many;
}

bool ui_indents(const sw_ui *ui) {
    const struct hit *h = editable(ui, ui->focus);
    return h && h->indents;
}

void ui_point(sw_ui *ui, uint64_t id, int x, int y, bool drag) {
    if (!drag)
        ui->focus = UI_NO_WIDGET;
    const struct hit *h = editable(ui, id);
    if (!h)
        return;
    ui->focus = id;
    float col = ((float)x - h->x - h->inset) / h->advance;
    float line = h->many ? ((float)y - h->y - h->top) / h->line : 0;
    ui_edit(ui, (struct edit_event){ .op = EDIT_POINT,
                                     .column = col < 0 ? 0 : (int)(col + 0.5f),
                                     .line = line < 0 ? 0 : (int)line,
                                     .shift = drag });
}

void ui_tab(sw_ui *ui, bool backwards) {
    int count = ui->last_hit_count;
    int i = backwards ? 0 : count - 1;
    for (int j = 0; j < count; j++)
        if (ui->last_hits[j].id == ui->focus)
            i = j;
    for (int j = 0; j < count; j++) {
        i = (i + (backwards ? count - 1 : 1)) % count;
        const struct hit *h = &ui->last_hits[i];
        if (!h->advance)
            continue;
        ui->focus = h->id;
        /* Selecting a whole page of text invites losing it. */
        if (h->many) {
            ui_edit(ui, (struct edit_event){ .op = EDIT_END, .far = true });
        } else {
            sw__reveal(ui, h->node);
            ui_edit(ui, (struct edit_event){ .op = EDIT_ALL });
        }
        break;
    }
}

static size_t boundary(const char *text, size_t at) {
    while (at && ((unsigned char)text[at] & 0xc0) == 0x80)
        at--;
    return at;
}

static size_t forward(const char *text, size_t at) {
    const char *p = text + at;
    if (*p)
        utf8_next(&p);
    return (size_t)(p - text);
}

/* Bytes will do: all of a character above ASCII counts as part of a word. */
static bool word_byte(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || (unsigned char)c >= 0x80;
}

static size_t word_left(const char *text, size_t at) {
    while (at && !word_byte(text[at - 1]))
        at--;
    while (at && word_byte(text[at - 1]))
        at--;
    return at;
}

static size_t word_right(const char *text, size_t at) {
    while (text[at] && !word_byte(text[at]))
        at++;
    while (text[at] && word_byte(text[at]))
        at++;
    return at;
}

/* A line on the screen. A caret at next is on the one after it. */
struct row {
    size_t start, end, next;
    int index;
    bool last;
};

/* The row that holds the byte at, or row number index, whichever is first. */
static struct row find_row(sw_ui *ui, const struct hit *h, const char *text,
                           size_t at, int index) {
    const char *p = text;

    sw__text_size(ui, h->text_px);
    for (int i = 0;; i++) {
        struct text_line line = canvas_next_line(ui->font, &p, h->room, h->tab);
        struct row row = {
            .start = (size_t)(line.start - text),
            .end = (size_t)(line.end - text),
            .next = p ? (size_t)(p - text) : 0,
            .index = i,
            .last = !p,
        };
        if (row.last || at < row.next || i == index)
            return row;
    }
}

/* The last place for the caret on a row. */
static size_t row_end(const char *text, const struct row *row) {
    /* Broken inside a word: after its last letter is the next row. */
    return row->last || row->end < row->next ? row->end
                                             : boundary(text, row->next - 1);
}

static size_t in_row(const char *text, const struct row *row, int column,
                     int tab) {
    size_t end = row_end(text, row), at = row->start;
    for (int from = 0; at < end; at = forward(text, at)) {
        int to = canvas_next_column((unsigned char)text[at], from, tab);
        /* A tab is wide: which end of it is nearer? */
        if (column < (from + to + 1) / 2)
            break;
        from = to;
    }
    return at;
}

static int column_of(const char *text, size_t from, size_t to, int tab) {
    int column = 0;
    for (; from < to; from = forward(text, from))
        column = canvas_next_column((unsigned char)text[from], column, tab);
    return column;
}

/* Undo. */

enum { MOST_CHANGES = 1000, MOST_BYTES = 8 << 20 };

static uint64_t hash_text(const char *text) {
    size_t len = strlen(text);
    uint64_t h = len, word;
    for (; len >= sizeof word; len -= sizeof word, text += sizeof word) {
        memcpy(&word, text, sizeof word);
        h = (h ^ word) * UINT64_C(0x9e3779b97f4a7c15);
        h ^= h >> 32;
    }
    word = 0;
    memcpy(&word, text, len);
    h = (h ^ word) * UINT64_C(0x9e3779b97f4a7c15);
    return h ^ h >> 32;
}

/* Forget the changes from first up to last. */
static void drop(struct field *f, int first, int last) {
    for (int i = first; i < last; i++) {
        struct change *c = &f->changes[i];
        f->bytes -= c->old_len + c->new_len;
        free(c->old);
        free(c->new);
    }
    if (last < f->count)
        memmove(f->changes + first, f->changes + last,
                (size_t)(f->count - last) * sizeof *f->changes);
    f->count -= last - first;
    if (f->at > last)
        f->at -= last - first;
    else if (f->at > first)
        f->at = first;
}

static struct field *find_field(sw_ui *ui, uint64_t id) {
    for (int i = 0; id && i < (int)(sizeof ui->fields / sizeof *ui->fields);
         i++)
        if (ui->fields[i].id == id)
            return &ui->fields[i];
    return NULL;
}

/* The same, but one that wasn't used for long makes way for a new one. */
static struct field *use_field(sw_ui *ui, uint64_t id) {
    struct field *f = find_field(ui, id);
    if (!f) {
        f = &ui->fields[0];
        for (int i = 1; i < (int)(sizeof ui->fields / sizeof *ui->fields); i++)
            if (ui->fields[i].used < f->used)
                f = &ui->fields[i];
        drop(f, 0, f->count);
        free(f->changes);
        *f = (struct field){ .id = id, .editor = { .id = id } };
    }
    f->used = ++ui->field_clock;
    return f;
}

void ui_free_fields(sw_ui *ui) {
    for (int i = 0; i < (int)(sizeof ui->fields / sizeof *ui->fields); i++) {
        drop(&ui->fields[i], 0, ui->fields[i].count);
        free(ui->fields[i].changes);
    }
}

/* n bytes of a, then m of b. */
static char *join(const char *a, size_t n, const char *b, size_t m) {
    char *both = malloc(n + m + 1);
    if (both) {
        memcpy(both, a, n);
        memcpy(both + n, b, m);
    }
    return both;
}

/* Typing goes back a word at a time, and deleting in one go. */
static bool joins(struct field *f, const char *text, size_t lo, size_t hi,
                  const char *insert, size_t n) {
    if (!f->at || f->at < f->count)
        return false;
    struct change *c = &f->changes[f->at - 1];
    if (!c->typed)
        return false;
    char *grown;
    if (n && lo == hi && c->new_len && lo == c->at + c->new_len) {
        if (*insert == '\n' || (!word_byte(text[lo - 1]) && word_byte(*insert)))
            return false;
        grown = join(c->new, c->new_len, insert, n);
        if (!grown)
            return false;
        free(c->new);
        c->new = grown;
        c->new_len += n;
    } else if (!n && !c->new_len && (hi == c->at || lo == c->at)) {
        grown = hi == c->at ? join(text + lo, hi - lo, c->old, c->old_len)
                            : join(c->old, c->old_len, text + lo, hi - lo);
        if (!grown)
            return false;
        free(c->old);
        c->old = grown;
        c->at = lo;
        c->old_len += hi - lo;
    } else {
        return false;
    }
    f->bytes += n + hi - lo;
    return true;
}

static void put(char *text, size_t at, size_t old_len, const char *with,
                size_t n) {
    memmove(text + at + n, text + at + old_len,
            strlen(text + at + old_len) + 1);
    memcpy(text + at, with, n);
}

/* Put insert in place of lo to hi. It fits. */
static bool replace(struct field *f, struct editor *e, char *text, size_t lo,
                    size_t hi, const char *insert, size_t n, bool typed) {
    if (n == hi - lo && !memcmp(text + lo, insert, n)) {
        e->cursor = e->anchor = hi;
        return false;
    }
    /* The app put something else in the field: no way back from there. */
    if (f->count && f->hash != hash_text(text))
        drop(f, 0, f->count);
    if (!typed || !joins(f, text, lo, hi, insert, n)) {
        drop(f, f->at, f->count);
        struct change c = {
            .at = lo,
            .old_len = hi - lo,
            .new_len = n,
            .cursor = e->cursor,
            .anchor = e->anchor,
            .old = join(text + lo, hi - lo, "", 0),
            .new = join(insert, n, "", 0),
            .typed = typed,
        };
        if (f->count == f->capacity) {
            int more = f->capacity ? f->capacity * 2 : 16;
            struct change *grown =
                realloc(f->changes, (size_t)more * sizeof *f->changes);
            if (grown) {
                f->changes = grown;
                f->capacity = more;
            }
        }
        if (c.old && c.new && f->count < f->capacity) {
            f->changes[f->count++] = c;
            f->at = f->count;
            f->bytes += c.old_len + c.new_len;
        } else { /* no memory: edit all the same */
            free(c.old);
            free(c.new);
            drop(f, 0, f->count);
        }
    }
    while (f->count > MOST_CHANGES || (f->count > 1 && f->bytes > MOST_BYTES))
        drop(f, 0, 1);
    put(text, lo, hi - lo, insert, n);
    f->hash = hash_text(text);
    e->cursor = e->anchor = lo + n;
    return true;
}

static bool go_back(struct field *f, struct editor *e, char *text, size_t cap,
                    bool redo) {
    if (f->count && f->hash != hash_text(text))
        drop(f, 0, f->count);
    if (redo ? f->at == f->count : !f->at)
        return false;
    struct change *c = &f->changes[redo ? f->at : f->at - 1];
    size_t from = redo ? c->old_len : c->new_len;
    size_t to = redo ? c->new_len : c->old_len;
    if (strlen(text) - from + to >= cap)
        return false;
    put(text, c->at, from, redo ? c->new : c->old, to);
    f->at += redo ? 1 : -1;
    c->typed = false;
    f->hash = hash_text(text);
    e->cursor = redo ? c->at + to : c->cursor;
    e->anchor = redo ? e->cursor : c->anchor;
    e->goal = 0;
    return true;
}

/* Code. */

static size_t line_start(const char *text, size_t at) {
    while (at && text[at - 1] != '\n')
        at--;
    return at;
}

/* How many spaces the text indents with, or 0 for tabs. */
static size_t indent_of(const char *text) {
    size_t least = 0;
    for (const char *line = text; line; line = strchr(line, '\n')) {
        line += *line == '\n';
        if (*line == '\t')
            return 0;
        size_t n = strspn(line, " ");
        if (n > 1 && (!least || n < least))
            least = n;
    }
    return least > 8 ? 8 : least;
}

/* Tab and Shift+Tab: a tab at the caret, or whole lines in or out. */
static bool indent(struct field *f, struct editor *e, char *text, size_t cap,
                   size_t lo, size_t hi, bool out, int tab) {
    static const char spaces[] = "        ";
    size_t unit = indent_of(text), first = line_start(text, lo);
    bool block = memchr(text + lo, '\n', hi - lo) != NULL;
    const char *with = unit ? spaces : "\t";

    if (!block && !out) {
        size_t col = (size_t)column_of(text, first, lo, tab);
        size_t n = unit ? unit - col % unit : 1;
        if (strlen(text) - (hi - lo) + n >= cap)
            return false;
        return replace(f, e, text, lo, hi, with, n, false);
    }
    /* Not the line that a selection only just reaches. */
    size_t last = block && text[hi - 1] == '\n' ? hi - 1 : hi;
    last += strcspn(text + last, "\n");
    size_t lines = 1, n = 0, step = unit ? unit : 1;
    for (size_t i = first; i < last; i++)
        lines += text[i] == '\n';
    char *made = malloc(last - first + lines * step + 1);
    if (!made)
        return false;
    for (size_t at = first; at <= last; at++) {
        size_t len = strcspn(text + at, "\n");
        if (out && text[at] == '\t') {
            at++;
            len--;
        } else if (out) {
            size_t cut = strspn(text + at, " ");
            size_t most = unit ? unit : (size_t)tab;
            cut = cut < most ? cut : most;
            at += cut;
            len -= cut;
        } else if (len) {
            memcpy(made + n, with, step);
            n += step;
        }
        memcpy(made + n, text + at, len);
        n += len;
        at += len;
        if (at < last)
            made[n++] = '\n';
    }
    size_t len = strlen(text), cursor = e->cursor, was = last - first;
    bool changed =
        len - was + n < cap && replace(f, e, text, first, last, made, n, false);
    free(made);
    if (block) {
        e->anchor = first;
        e->cursor = first + (changed ? n : was);
    } else {
        size_t less = changed ? was - n : 0;
        e->cursor = e->anchor = cursor > first + less ? cursor - less : first;
    }
    return changed;
}

static bool edit(sw_ui *ui, struct field *f, struct editor *e, char *text,
                 size_t cap, const struct edit_event *ev,
                 const struct hit *many) {
    size_t len = strlen(text), pos = e->cursor;
    size_t lo = pos < e->anchor ? pos : e->anchor,
           hi = pos > e->anchor ? pos : e->anchor;
    int goal = 0;
    switch (ev->op) {
    case EDIT_POINT:
        if (many) {
            struct row row = find_row(ui, many, text, SIZE_MAX, ev->line);
            pos = in_row(text, &row, ev->column, many->tab);
            break;
        }
        pos = 0;
        for (int i = 0; i < ev->column && text[pos]; i++)
            pos = forward(text, pos);
        break;
    case EDIT_HOME:
    case EDIT_END: {
        bool home = ev->op == EDIT_HOME;
        if (many && !ev->far) {
            struct row row = find_row(ui, many, text, pos, -1);
            pos = home ? row.start : row_end(text, &row);
        } else {
            pos = home ? 0 : len;
        }
        break;
    }
    case EDIT_UP:
    case EDIT_DOWN: {
        if (!many)
            return false;
        struct row row = find_row(ui, many, text, pos, -1);
        int by = ev->far ? many->page : 1;
        goal =
            e->goal ? e->goal : column_of(text, row.start, pos, many->tab) + 1;
        if (ev->op == EDIT_UP && row.index == 0) {
            pos = 0;
        } else if (ev->op == EDIT_DOWN && row.last) {
            pos = len;
        } else {
            int to = ev->op == EDIT_DOWN ? row.index + by
                     : row.index > by    ? row.index - by
                                         : 0;
            row = find_row(ui, many, text, SIZE_MAX, to);
            pos = in_row(text, &row, goal - 1, many->tab);
        }
        break;
    }
    case EDIT_LEFT:
        pos = (!ev->shift && lo != hi) ? lo
              : ev->far                ? word_left(text, pos)
                                       : boundary(text, pos ? pos - 1 : 0);
        break;
    case EDIT_RIGHT:
        pos = (!ev->shift && lo != hi) ? hi
              : ev->far                ? word_right(text, pos)
                                       : forward(text, pos);
        break;
    case EDIT_ALL:
        e->anchor = 0;
        e->cursor = len;
        return false;
    case EDIT_SELECT:
        e->anchor = boundary(text, ev->from < len ? ev->from : len);
        e->cursor = boundary(text, ev->to < len ? ev->to : len);
        e->goal = 0;
        f->asked = true;
        f->from = ev->from;
        f->to = ev->to;
        return false;
    case EDIT_SUBMIT:
        return false;
    case EDIT_UNDO:
    case EDIT_REDO:
        return go_back(f, e, text, cap, ev->op == EDIT_REDO);
    case EDIT_TAB:
        e->goal = 0;
        return many && indent(f, e, text, cap, lo, hi, ev->shift, many->tab);
    case EDIT_COPY:
    case EDIT_CUT:
        if (lo == hi || !ui->copy_selection ||
            !ui->copy_selection(ui->clipboard, ev->serial, text + lo,
                                hi - lo) ||
            ev->op == EDIT_COPY)
            return false;
    /* fall through */
    case EDIT_INSERT:
    case EDIT_BACKSPACE:
    case EDIT_DELETE: {
        if (lo == hi && ev->op == EDIT_BACKSPACE && lo)
            lo = ev->far ? word_left(text, lo) : boundary(text, lo - 1);
        if (lo == hi && ev->op == EDIT_DELETE)
            hi = ev->far ? word_right(text, hi) : forward(text, hi);
        const char *insert = ev->paste ? ev->paste : ev->text;
        char line[128];
        bool typed = !ev->paste || ev->typed;
        if (many && many->indents && typed && !strcmp(insert, "\n")) {
            size_t from = line_start(text, lo);
            size_t in = strspn(text + from, " \t");
            in = in < lo - from ? in : lo - from;
            in = in < sizeof line - 2 ? in : sizeof line - 2;
            line[0] = '\n';
            memcpy(line + 1, text + from, in);
            line[in + 1] = 0;
            insert = line;
        }
        size_t n = ev->op == EDIT_INSERT ? strlen(insert) : 0;
        size_t available = cap - 1 - (len - (hi - lo));
        if (n > available) {
            n = boundary(insert, available);
            if (!n)
                return false;
        }
        e->goal = 0;
        return replace(f, e, text, lo, hi, insert, n,
                       ev->op != EDIT_CUT && typed);
    }
    }
    e->cursor = pos;
    e->goal = goal;
    if (!ev->shift)
        e->anchor = pos;
    return false;
}

bool ui_edit_buffer(sw_ui *ui, uint64_t id, char *text, size_t cap) {
    struct field *f = ui->focus == id ? use_field(ui, id) : find_field(ui, id);
    struct editor e = { .id = id };
    if (ui->previous_editor.id == id)
        e = ui->previous_editor;
    else if (f)
        e = f->editor;
    size_t len = strlen(text);
    e.cursor = boundary(text, e.cursor < len ? e.cursor : len);
    e.anchor = boundary(text, e.anchor < len ? e.anchor : len);
    const struct hit *hit = editable(ui, id);
    bool changed = false;
    ui->submitted = false;
    if (f)
        f->asked = false;
    for (int i = 0; i < ui->event_count; i++) {
        const struct edit_event *ev = &ui->events[i];
        if (ev->target != id)
            continue;
        if (ev->op == EDIT_SUBMIT) {
            ui->submitted = true;
            continue;
        }
        f = f ? f : use_field(ui, id);
        changed |=
            edit(ui, f, &e, text, cap, ev, hit && hit->many ? hit : NULL);
        /* What only selects or copies leaves the view alone. */
        e.moved |= ev->op != EDIT_ALL && ev->op != EDIT_COPY;
    }
    if (ui->focus == id)
        ui->editor = e;
    if (f)
        f->editor = e;
    if (changed || ui->submitted)
        ui->acted = true;
    return changed;
}

struct editor *ui_editor(sw_ui *ui, uint64_t id) {
    if (id && ui->editor.id == id)
        return &ui->editor;
    struct field *f = find_field(ui, id);
    return f ? &f->editor : NULL;
}

void ui_select(sw_ui *ui, uint64_t id, const char *text, size_t start,
               size_t end) {
    size_t len = strlen(text);
    struct field *f = use_field(ui, id);
    struct editor e = f->editor, old = e;
    bool follows = false; /* what was inserted just now */

    for (int i = ui->old_events; i < ui->event_count; i++)
        follows |=
            ui->events[i].target == id && ui->events[i].op != EDIT_SELECT;
    /* The app may have changed its text since it was drawn, so where this
     * is in it is settled when it is drawn again. */
    ui_queue(
        ui, id,
        (struct edit_event){ .op = EDIT_SELECT, .from = start, .to = end });
    bool beyond = start > len || end > len;
    if (beyond && !(f->asked && f->from == start && f->to == end))
        ui->acted = true;
    if (follows)
        return;
    e.anchor = boundary(text, start < len ? start : len);
    e.cursor = boundary(text, end < len ? end : len);
    e.moved = true;
    e.goal = 0;
    /* Something drawn earlier may have shown the old one. */
    if (e.anchor != old.anchor || e.cursor != old.cursor)
        ui->acted = true;
    f->editor = e;
    if (ui->focus == id)
        ui->editor = e;
}

char *ui_clean_paste(const char *text, bool many) {
    char *clean = malloc(strlen(text) + 1), *out = clean;
    if (!clean)
        return NULL;
    while (*text) {
        const char *start = text;
        uint32_t cp = utf8_next(&text);
        if (cp == '\r' || cp == '\n') {
            if (!many)
                break;
            if (cp == '\r' && *text == '\n')
                text++;
            *out++ = '\n';
        } else if (cp == '\t') { /* the font has no tab */
            *out++ = many ? '\t' : ' ';
        } else if (cp >= 32 && cp != 127 &&
                   !(cp == 0xfffd && text - start == 1)) {
            memcpy(out, start, (size_t)(text - start));
            out += text - start;
        }
    }
    *out = 0;
    if (out == clean) {
        free(clean);
        return NULL;
    }
    return clean;
}
