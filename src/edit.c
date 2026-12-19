/* Events carry the identity that had focus when the key arrived. The app
 * supplies its buffer later, during draw, possibly in a different order. */
#include "ui.h"
#include <string.h>

void ui_point(struct swan_ui *ui, uint64_t id, int x, bool drag)
{
	if (!drag)
		ui->focus = UI_NO_WIDGET;
	for (int i = 0; i < ui->last_hit_count; i++) {
		const struct hit *h = &ui->last_hits[i];
		if (h->id != id || !h->advance)
			continue;
		ui->focus = id;
		float col = ((float)x - h->x - h->inset) / h->advance;
		ui_edit(ui, (struct edit_event){
				    .op = EDIT_POINT,
				    .column = col < 0 ? 0 : (int)(col + 0.5f),
				    .shift = drag });
		return;
	}
}

void ui_tab(struct swan_ui *ui, bool backwards)
{
	int count = ui->last_hit_count;
	int i = backwards ? 0 : count - 1;
	for (int j = 0; j < count; j++)
		if (ui->last_hits[j].id == ui->focus)
			i = j;
	for (int j = 0; j < count; j++) {
		i = (i + (backwards ? count - 1 : 1)) % count;
		if (ui->last_hits[i].advance) {
			ui->focus = ui->last_hits[i].id;
			swan__reveal(ui, ui->last_hits[i].node);
			ui_edit(ui, (struct edit_event){ .op = EDIT_ALL });
			break;
		}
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

static bool edit(struct swan_ui *ui, struct editor *e, char *text, size_t cap,
		 const struct edit_event *ev)
{
	size_t len = strlen(text), pos = e->cursor;
	size_t lo = pos < e->anchor ? pos : e->anchor,
	       hi = pos > e->anchor ? pos : e->anchor;
	switch (ev->op) {
	case EDIT_POINT:
		pos = 0;
		for (int i = 0; i < ev->column && text[pos]; i++)
			pos = forward(text, pos);
		break;
	case EDIT_HOME:
		pos = 0;
		break;
	case EDIT_END:
		pos = len;
		break;
	case EDIT_LEFT:
		pos = (!ev->shift && lo != hi) ?
			      lo :
			      boundary(text, pos ? pos - 1 : 0);
		break;
	case EDIT_RIGHT:
		pos = (!ev->shift && lo != hi) ? hi : forward(text, pos);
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
			lo = boundary(text, lo - 1);
		if (lo == hi && ev->op == EDIT_DELETE)
			hi = forward(text, hi);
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
		return changed;
	}
	}
	e->cursor = pos;
	if (!ev->shift)
		e->anchor = pos;
	return false;
}

bool ui_edit_buffer(struct swan_ui *ui, uint64_t id, char *text, size_t cap)
{
	struct editor e = ui->previous_editor.id == id ?
				  ui->previous_editor :
				  (struct editor){ .id = id };
	size_t len = strlen(text);
	e.cursor = boundary(text, e.cursor < len ? e.cursor : len);
	e.anchor = boundary(text, e.anchor < len ? e.anchor : len);
	bool changed = false;
	ui->submitted = false;
	for (int i = 0; i < ui->event_count; i++) {
		const struct edit_event *ev = &ui->events[i];
		if (ev->target != id)
			continue;
		if (ev->op == EDIT_SUBMIT)
			ui->submitted = true;
		else
			changed |= edit(ui, &e, text, cap, ev);
	}
	if (ui->focus == id)
		ui->editor = e;
	if (changed || ui->submitted)
		ui->acted = true;
	return changed;
}
