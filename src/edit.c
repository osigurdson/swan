/* Events carry the identity that had focus when the key arrived. The app
 * supplies its buffer later, during draw, possibly in a different order. */
#include "ui.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static const struct hit *editable(const sw_ui *ui, uint64_t id)
{
	for (int i = 0; id && i < ui->last_hit_count; i++)
		if (ui->last_hits[i].id == id && ui->last_hits[i].advance)
			return &ui->last_hits[i];
	return NULL;
}

bool ui_many_lines(const sw_ui *ui)
{
	const struct hit *h = editable(ui, ui->focus);
	return h && h->many;
}

void ui_point(sw_ui *ui, uint64_t id, int x, int y, bool drag)
{
	if (!drag)
		ui->focus = UI_NO_WIDGET;
	const struct hit *h = editable(ui, id);
	if (!h)
		return;
	ui->focus = id;
	float col = ((float)x - h->x - h->inset) / h->advance;
	float line = h->many ? ((float)y - h->y - h->top) / h->line : 0;
	ui_edit(ui,
		(struct edit_event){ .op = EDIT_POINT,
				     .column = col < 0 ? 0 : (int)(col + 0.5f),
				     .line = line < 0 ? 0 : (int)line,
				     .shift = drag });
}

void ui_tab(sw_ui *ui, bool backwards)
{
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
			ui_edit(ui, (struct edit_event){ .op = EDIT_END,
							 .far = true });
		} else {
			sw__reveal(ui, h->node);
			ui_edit(ui, (struct edit_event){ .op = EDIT_ALL });
		}
		break;
	}
}

static size_t boundary(const char *text, size_t at)
{
	while (at && ((unsigned char)text[at] & 0xc0) == 0x80)
		at--;
	return at;
}

static size_t forward(const char *text, size_t at)
{
	const char *p = text + at;
	if (*p)
		utf8_next(&p);
	return (size_t)(p - text);
}

/* Bytes will do: all of a character above ASCII counts as part of a word. */
static bool word_byte(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
	       (c >= '0' && c <= '9') || c == '_' || (unsigned char)c >= 0x80;
}

static size_t word_left(const char *text, size_t at)
{
	while (at && !word_byte(text[at - 1]))
		at--;
	while (at && word_byte(text[at - 1]))
		at--;
	return at;
}

static size_t word_right(const char *text, size_t at)
{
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
			   size_t at, int index)
{
	const char *p = text;

	sw__text_size(ui, h->text_px);
	for (int i = 0;; i++) {
		struct text_line line =
			canvas_next_line(ui->font, &p, h->room, true);
		struct row row = { .start = (size_t)(line.start - text),
				   .end = (size_t)(line.end - text),
				   .next = p ? (size_t)(p - text) : 0,
				   .index = i,
				   .last = !p };
		if (row.last || at < row.next || i == index)
			return row;
	}
}

/* The last place for the caret on a row. */
static size_t row_end(const char *text, const struct row *row)
{
	/* Broken inside a word: after its last letter is the next row. */
	return row->last || row->end < row->next ?
		       row->end :
		       boundary(text, row->next - 1);
}

static size_t in_row(const char *text, const struct row *row, int column)
{
	size_t end = row_end(text, row), at = row->start;
	while (column-- > 0 && at < end)
		at = forward(text, at);
	return at;
}

static int column_of(const char *text, size_t from, size_t to)
{
	int column = 0;
	for (; from < to; from = forward(text, from))
		column++;
	return column;
}

static bool edit(sw_ui *ui, struct editor *e, char *text, size_t cap,
		 const struct edit_event *ev, const struct hit *many)
{
	size_t len = strlen(text), pos = e->cursor;
	size_t lo = pos < e->anchor ? pos : e->anchor,
	       hi = pos > e->anchor ? pos : e->anchor;
	int goal = 0;
	switch (ev->op) {
	case EDIT_POINT:
		if (many) {
			struct row row =
				find_row(ui, many, text, SIZE_MAX, ev->line);
			pos = in_row(text, &row, ev->column);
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
		goal = e->goal ? e->goal : column_of(text, row.start, pos) + 1;
		if (ev->op == EDIT_UP && row.index == 0) {
			pos = 0;
		} else if (ev->op == EDIT_DOWN && row.last) {
			pos = len;
		} else {
			int to = ev->op == EDIT_DOWN ? row.index + by :
				 row.index > by	     ? row.index - by :
						       0;
			row = find_row(ui, many, text, SIZE_MAX, to);
			pos = in_row(text, &row, goal - 1);
		}
		break;
	}
	case EDIT_LEFT:
		pos = (!ev->shift && lo != hi) ? lo :
		      ev->far ? word_left(text, pos) :
				boundary(text, pos ? pos - 1 : 0);
		break;
	case EDIT_RIGHT:
		pos = (!ev->shift && lo != hi) ? hi :
		      ev->far		       ? word_right(text, pos) :
						 forward(text, pos);
		break;
	case EDIT_ALL:
		e->anchor = 0;
		e->cursor = len;
		return false;
	case EDIT_SUBMIT:
		return false;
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
			lo = ev->far ? word_left(text, lo) :
				       boundary(text, lo - 1);
		if (lo == hi && ev->op == EDIT_DELETE)
			hi = ev->far ? word_right(text, hi) : forward(text, hi);
		const char *insert = ev->paste ? ev->paste : ev->text;
		size_t n = ev->op == EDIT_INSERT ? strlen(insert) : 0;
		size_t available = cap - 1 - (len - (hi - lo));
		if (n > available) {
			n = boundary(insert, available);
			if (!n)
				return false;
		}
		bool changed = n != hi - lo || memcmp(text + lo, insert, n);
		memmove(text + lo + n, text + hi, len - hi + 1);
		memcpy(text + lo, insert, n);
		e->cursor = e->anchor = lo + n;
		e->goal = 0;
		return changed;
	}
	}
	e->cursor = pos;
	e->goal = goal;
	if (!ev->shift)
		e->anchor = pos;
	return false;
}

bool ui_edit_buffer(sw_ui *ui, uint64_t id, char *text, size_t cap)
{
	struct editor e = ui->previous_editor.id == id ?
				  ui->previous_editor :
				  (struct editor){ .id = id };
	size_t len = strlen(text);
	e.cursor = boundary(text, e.cursor < len ? e.cursor : len);
	e.anchor = boundary(text, e.anchor < len ? e.anchor : len);
	const struct hit *hit = editable(ui, id);
	bool changed = false;
	ui->submitted = false;
	for (int i = 0; i < ui->event_count; i++) {
		const struct edit_event *ev = &ui->events[i];
		if (ev->target != id)
			continue;
		if (ev->op == EDIT_SUBMIT) {
			ui->submitted = true;
			continue;
		}
		changed |= edit(ui, &e, text, cap, ev,
				hit && hit->many ? hit : NULL);
		/* What only selects or copies leaves the view alone. */
		e.moved |= ev->op != EDIT_ALL && ev->op != EDIT_COPY;
	}
	if (ui->focus == id)
		ui->editor = e;
	if (changed || ui->submitted)
		ui->acted = true;
	return changed;
}

char *ui_clean_paste(const char *text, bool many)
{
	size_t tabs = 0;
	for (const char *p = text; *p; p++)
		tabs += *p == '\t';
	char *clean = malloc(strlen(text) + 3 * tabs + 1), *out = clean;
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
			int spaces = many ? 4 : 1;
			memset(out, ' ', (size_t)spaces);
			out += spaces;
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
