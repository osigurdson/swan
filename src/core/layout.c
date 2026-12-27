/* Flex-style layout: see layout.h. Two loops over the node array and no
 * recursion. Overflow is allowed: when children don't fit, they stick out
 * rather than shrink, and sizes never go negative. Children that scroll are
 * the exception, giving up height, and labels that wrap or truncate and divs
 * with one inside, giving up width. */
#include "layout.h"
#include <math.h>
#include <stddef.h>

static float clamp0(float v)
{
	return v < 0 ? 0 : v;
}

struct layout_node layout_default(void)
{
	return (struct layout_node){
		.parent = LAYOUT_NONE,
		.first_child = LAYOUT_NONE,
		.last_child = LAYOUT_NONE,
		.next_sibling = LAYOUT_NONE,
		.dir = LAYOUT_COL,
		.w_mode = LAYOUT_AUTO,
		.h_mode = LAYOUT_AUTO,
		.justify = LAYOUT_START,
		.items = LAYOUT_START,
		.floor_w = -1,
		.cap_w = INFINITY,
	};
}

float layout_limit_w(const struct layout_node *n, float w)
{
	w = w > n->cap_w ? n->cap_w : w;
	return w < n->floor_w ? n->floor_w : w;
}

void layout_append(struct layout_node *nodes, int parent, int child)
{
	struct layout_node *p = &nodes[parent];

	nodes[child].parent = parent;
	nodes[child].next_sibling = LAYOUT_NONE;
	if (p->last_child == LAYOUT_NONE) {
		p->first_child = child;
	} else {
		nodes[p->last_child].next_sibling = child;
	}
	p->last_child = child;
}

void layout_detach(struct layout_node *nodes, int child)
{
	struct layout_node *p = &nodes[nodes[child].parent];
	int before = LAYOUT_NONE, c = p->first_child;

	nodes[child].absolute = true;
	while (c != LAYOUT_NONE && c != child) {
		before = c;
		c = nodes[c].next_sibling;
	}
	if (c == LAYOUT_NONE) {
		return;
	}
	if (before == LAYOUT_NONE) {
		p->first_child = nodes[c].next_sibling;
	} else {
		nodes[before].next_sibling = nodes[c].next_sibling;
	}
	if (p->last_child == c) {
		p->last_child = before;
	}
	nodes[c].next_sibling = LAYOUT_NONE;
}

/* The tallest of the grid row starting at child c. Sets *next to the first
 * child of the row after it. */
static float grid_row(const struct layout_node *nodes, int c, int columns,
		      int *next)
{
	float height = 0;

	for (int i = 0; i < columns && c != LAYOUT_NONE; i++) {
		if (nodes[c].natural_h > height) {
			height = nodes[c].natural_h;
		}
		c = nodes[c].next_sibling;
	}
	*next = c;
	return height;
}

/* The natural height of a grid's rows and the gaps between them. */
static float grid_height(const struct layout_node *nodes,
			 const struct layout_node *n, int *rows)
{
	float height = 0;

	*rows = 0;
	for (int c = n->first_child; c != LAYOUT_NONE; (*rows)++) {
		height += grid_row(nodes, c, n->columns, &c);
	}
	return *rows > 1 ? height + n->gap * (float)(*rows - 1) : height;
}

/* Does k give up size along its parent's direction when short of room? As in
 * CSS, it goes down to its minimum: 0 for what scrolls, the longest word of a
 * label that wraps. */
static bool gives_way(const struct layout_node *k, bool row)
{
	return row ? (k->shrinks || k->container) && k->w_mode == LAYOUT_AUTO &&
			       k->min_w < k->natural_w :
		     k->scroll && k->h_mode == LAYOUT_AUTO;
}

/* Will arrange stretch or squeeze k to fit across its parent n? */
static bool fills_cross(const struct layout_node *n,
			const struct layout_node *k, bool row)
{
	unsigned char mode = row ? k->h_mode : k->w_mode;

	return mode == LAYOUT_FULL ||
	       (mode == LAYOUT_AUTO && n->items == LAYOUT_STRETCH);
}

/* The least a row or column can be: the minimum of each child that arrange
 * can make smaller, and the natural size of the rest. */
static void measure_min(const struct layout_node *nodes, struct layout_node *n)
{
	bool row = n->dir == LAYOUT_ROW;
	float main = 0, cross = 0;
	int kids = 0;

	for (int c = n->first_child; c != LAYOUT_NONE;
	     c = nodes[c].next_sibling) {
		const struct layout_node *k = &nodes[c];
		unsigned char mode = row ? k->w_mode : k->h_mode;
		bool squeezed = k->basis_zero || mode == LAYOUT_FULL ||
				gives_way(k, row);
		bool fills = fills_cross(n, k, row) ||
			     (!row && gives_way(k, true));
		float m = row ? (squeezed ? k->min_w : k->natural_w) :
				(squeezed ? k->min_h : k->natural_h);
		float x = row ? (fills ? k->min_h : k->natural_h) :
				(fills ? k->min_w : k->natural_w);
		main += m;
		cross = x > cross ? x : cross;
		kids++;
	}
	if (kids > 1) {
		main += n->gap * (float)(kids - 1);
	}
	n->min_w = (row ? main : cross) + n->pad[LAYOUT_LEFT] +
		   n->pad[LAYOUT_RIGHT];
	n->min_h = (row ? cross : main) + n->pad[LAYOUT_TOP] +
		   n->pad[LAYOUT_BOTTOM];
}

void layout_measure(struct layout_node *nodes, int count)
{
	for (int i = count - 1; i >= 0; i--) {
		struct layout_node *n = &nodes[i];

		if (n->columns > 0) {
			float widest = 0;
			int rows;

			for (int c = n->first_child; c != LAYOUT_NONE;
			     c = nodes[c].next_sibling) {
				if (nodes[c].natural_w > widest) {
					widest = nodes[c].natural_w;
				}
			}
			n->natural_w = widest * (float)n->columns +
				       n->gap * (float)(n->columns - 1) +
				       n->pad[LAYOUT_LEFT] +
				       n->pad[LAYOUT_RIGHT];
			n->natural_h = grid_height(nodes, n, &rows) +
				       n->pad[LAYOUT_TOP] +
				       n->pad[LAYOUT_BOTTOM];
			/* Columns stay equal however narrow, as in Tailwind. */
			n->min_w = n->gap * (float)(n->columns - 1) +
				   n->pad[LAYOUT_LEFT] + n->pad[LAYOUT_RIGHT];
			n->min_h = n->natural_h;
		} else if (n->container) {
			bool row = n->dir == LAYOUT_ROW;
			float main = 0, cross = 0;
			int kids = 0;

			for (int c = n->first_child; c != LAYOUT_NONE;
			     c = nodes[c].next_sibling) {
				float m = row ? nodes[c].natural_w :
						nodes[c].natural_h;
				float x = row ? nodes[c].natural_h :
						nodes[c].natural_w;
				main += m;
				cross = x > cross ? x : cross;
				kids++;
			}
			if (kids > 1) {
				main += n->gap * (float)(kids - 1);
			}
			n->natural_w = (row ? main : cross) +
				       n->pad[LAYOUT_LEFT] +
				       n->pad[LAYOUT_RIGHT];
			n->natural_h = (row ? cross : main) +
				       n->pad[LAYOUT_TOP] +
				       n->pad[LAYOUT_BOTTOM];
			measure_min(nodes, n);
		}
		if (n->scroll) {
			n->min_w = n->min_h = 0;
		}
		if (n->scroll && n->h_mode == LAYOUT_FIXED &&
		    n->natural_h > n->h)
			n->natural_w += SCROLL_GUTTER;
		if (n->w_mode == LAYOUT_FIXED) {
			n->natural_w = n->w;
			n->min_w = n->min_w < n->w ? n->min_w : n->w;
		}
		if (n->h_mode == LAYOUT_FIXED) {
			n->natural_h = n->h;
			n->min_h = n->min_h < n->h ? n->min_h : n->h;
		}
		/* As in CSS, a minimum replaces what the contents need. */
		n->natural_w = layout_limit_w(n, n->natural_w);
		n->min_w = layout_limit_w(n, n->floor_w >= 0 ? 0 : n->min_w);
	}
}

/* Keep a scrolling container's offset in range for the room it is short of.
 * Returns the width left for children beside any scrollbar. */
static float update_scroll(struct layout_scroll *scroll, float overflow,
			   float width)
{
	scroll->max = clamp0(overflow);
	if (scroll->offset > scroll->max) {
		scroll->offset = scroll->max;
	}
	return scroll->max > 0 ? clamp0(width - SCROLL_GUTTER) : width;
}

/* CSS's grid-cols-N: equal columns filled row by row. Each row is as tall as
 * its tallest child, and spare height is shared between the rows. */
static void arrange_grid(struct layout_node *nodes, int i)
{
	struct layout_node *n = &nodes[i];
	float cw =
		clamp0(n->width - n->pad[LAYOUT_LEFT] - n->pad[LAYOUT_RIGHT]);
	float ch =
		clamp0(n->height - n->pad[LAYOUT_TOP] - n->pad[LAYOUT_BOTTOM]);
	float top = n->y + n->pad[LAYOUT_TOP];
	int rows;
	float free = ch - grid_height(nodes, n, &rows);

	if (n->scroll) {
		cw = update_scroll(n->scroll, -free, cw);
		top -= n->scroll->offset;
	}
	float width = clamp0((cw - n->gap * (float)(n->columns - 1)) /
			     (float)n->columns);
	for (int c = n->first_child; c != LAYOUT_NONE;) {
		int next;
		float height = grid_row(nodes, c, n->columns, &next) +
			       clamp0(free) / (float)rows;
		float left = n->x + n->pad[LAYOUT_LEFT];

		for (; c != next; c = nodes[c].next_sibling) {
			struct layout_node *k = &nodes[c];
			bool fill = k->h_mode == LAYOUT_FULL ||
				    (k->h_mode == LAYOUT_AUTO &&
				     n->items == LAYOUT_STRETCH);

			k->width = layout_limit_w(
				k, k->w_mode == LAYOUT_FIXED ? k->w : width);
			k->height = fill ? height : k->natural_h;
			k->x = left;
			k->y = top;
			if (n->items == LAYOUT_CENTER) {
				k->y += (height - k->height) / 2;
			} else if (n->items == LAYOUT_END) {
				k->y += height - k->height;
			}
			left += width + n->gap;
		}
		top += height + n->gap;
	}
}

/* Children that can be smaller than their contents give up what a row or
 * column is missing, in proportion to their size. One that reaches its minimum
 * stays there, and the others give the rest. Returns what they gave. */
static float shrink_some(struct layout_node *nodes, const struct layout_node *n,
			 bool row, float missing, bool first)
{
	float given = 0;

	for (bool settled = true; settled && missing - given > 0.001f;) {
		float total = 0, left = missing - given;

		settled = false;
		for (int c = n->first_child; c != LAYOUT_NONE;
		     c = nodes[c].next_sibling) {
			const struct layout_node *k = &nodes[c];
			float main = row ? k->width : k->height;

			if (k->shrinks_first == first && gives_way(k, row) &&
			    main > (row ? k->min_w : k->min_h))
				total += main;
		}
		for (int c = n->first_child; total > 0 && c != LAYOUT_NONE;
		     c = nodes[c].next_sibling) {
			struct layout_node *k = &nodes[c];
			float *main = row ? &k->width : &k->height;
			float min = row ? k->min_w : k->min_h;

			if (k->shrinks_first != first || !gives_way(k, row) ||
			    *main <= min)
				continue;
			float want = left * *main / total;
			if (want >= *main - min) {
				want = *main - min;
				settled = true; /* share the rest again */
			}
			*main = want == *main - min ? min : *main - want;
			given += want;
		}
	}
	return given;
}

/* Labels that truncate go first, so that a short text beside one, such as a
 * size, isn't wrapped. In CSS that takes a shrink-0 on the size. */
static float shrink_children(struct layout_node *nodes,
			     const struct layout_node *n, bool row,
			     float missing)
{
	float given = shrink_some(nodes, n, row, missing, true);

	return given + shrink_some(nodes, n, row, missing - given, false);
}

/* Share out the free space among the children that grow, as CSS does. One that
 * grows from 0 is never smaller than its contents, and none is wider than its
 * limit. Those whose share is outside that get what they can have, and the
 * others share what is left. Returns the space nobody took, below 0 if the
 * children don't fit. */
static float grow_children(struct layout_node *nodes,
			   const struct layout_node *n, bool row, float free)
{
	for (int c = n->first_child; c != LAYOUT_NONE;
	     c = nodes[c].next_sibling) {
		nodes[c].settled = nodes[c].grow <= 0;
	}
	for (;;) {
		float total = 0, off = 0;

		for (int c = n->first_child; c != LAYOUT_NONE;
		     c = nodes[c].next_sibling) {
			total += nodes[c].settled ? 0 : nodes[c].grow;
		}
		if (total <= 0) {
			return free;
		}
		/* First to see which way the limits push, then to settle those
		 * they push that way. The rest may get another share. */
		float room = free > 0 ? free : 0;
		float share = room / total;
		for (int pass = 0; pass < 2; pass++) {
			for (int c = n->first_child; c != LAYOUT_NONE;
			     c = nodes[c].next_sibling) {
				struct layout_node *k = &nodes[c];
				float *main = row ? &k->width : &k->height;
				float least = !k->basis_zero ? 0 :
					      row	     ? k->min_w :
							       k->min_h;

				if (k->settled) {
					continue;
				}
				float want = *main + share * k->grow;
				float got = want < least ? least : want;
				got = row ? layout_limit_w(k, got) : got;
				if (pass == 0) {
					off += got - want;
				} else if (off > 0 ? got > want : got < want) {
					free -= got - *main;
					*main = got;
					k->settled = true;
				}
			}
			if (off == 0) {
				break;
			}
		}
		if (off != 0) {
			continue;
		}
		if (free <= 0) {
			return free;
		}
		for (int c = n->first_child; c != LAYOUT_NONE;
		     c = nodes[c].next_sibling) {
			struct layout_node *k = &nodes[c];
			float *main = row ? &k->width : &k->height;

			if (!k->settled) {
				*main += room * k->grow / total;
				*main = row ? layout_limit_w(k, *main) : *main;
			}
		}
		return 0;
	}
}

/* Size and place the children of container i, whose own rectangle is set. */
static void arrange_children(struct layout_node *nodes, int i)
{
	struct layout_node *n = &nodes[i];
	bool row = n->dir == LAYOUT_ROW;
	float cx = n->x + n->pad[LAYOUT_LEFT];
	float cy = n->y + n->pad[LAYOUT_TOP];
	float cw =
		clamp0(n->width - n->pad[LAYOUT_LEFT] - n->pad[LAYOUT_RIGHT]);
	float ch =
		clamp0(n->height - n->pad[LAYOUT_TOP] - n->pad[LAYOUT_BOTTOM]);
	float content_main = row ? cw : ch;
	float content_cross = row ? ch : cw;
	float used = 0, grow_total = 0;
	int kids = 0;

	/* Measure the main axis first. A scrollbar can change the available
	 * cross size, so resolve stretch only when placing the children. */
	for (int c = n->first_child; c != LAYOUT_NONE;
	     c = nodes[c].next_sibling) {
		struct layout_node *k = &nodes[c];
		unsigned char main_mode = row ? k->w_mode : k->h_mode;
		float main = k->basis_zero	      ? 0 :
			     main_mode == LAYOUT_FULL ? content_main :
			     row		      ? k->natural_w :
							k->natural_h;
		if (row) {
			main = k->basis_zero ? main : layout_limit_w(k, main);
			k->width = main;
		} else {
			k->height = main;
		}
		used += main;
		grow_total += k->grow;
		kids++;
	}
	float free = content_main - used - (kids ? n->gap * (kids - 1) : 0);
	if (grow_total > 0) {
		free = grow_children(nodes, n, row, free);
	}
	if (n->scroll) {
		content_cross = update_scroll(n->scroll, -free, cw);
		cy -= n->scroll->offset;
	} else if (free < 0) {
		free += shrink_children(nodes, n, row, -free);
	}
	if (kids == 0) {
		return;
	}

	/* What nobody grew into goes to justify. */
	float offset = 0, spacing = n->gap;
	if (free > 0) {
		switch (n->justify) {
		case LAYOUT_CENTER:
			offset = free / 2;
			break;
		case LAYOUT_END:
			offset = free;
			break;
		case LAYOUT_BETWEEN:
			if (kids > 1) {
				spacing += free / (float)(kids - 1);
			}
			break;
		default:
			break;
		}
	}

	float pos = (row ? cx : cy) + offset;
	for (int c = n->first_child; c != LAYOUT_NONE;
	     c = nodes[c].next_sibling) {
		struct layout_node *k = &nodes[c];
		float main = row ? k->width : k->height;
		float cross = fills_cross(n, k, row) ? content_cross :
			      row		     ? k->natural_h :
						       k->natural_w;
		if (!row && !fills_cross(n, k, row) && gives_way(k, true) &&
		    cross > content_cross) {
			cross = k->min_w > content_cross ? k->min_w :
							   content_cross;
		}
		if (!row) {
			cross = layout_limit_w(k, cross);
		}

		float along = 0;

		if (n->items == LAYOUT_CENTER) {
			along = (content_cross - cross) / 2;
		} else if (n->items == LAYOUT_END) {
			along = content_cross - cross;
		}
		if (row) {
			k->height = cross;
			k->x = pos;
			k->y = cy + along;
		} else {
			k->width = cross;
			k->y = pos;
			k->x = cx + along;
		}
		pos += main + spacing;
	}
}

/* One axis of an absolute child, in the padding box from start, size long.
 * near and far are the insets there. limits has the app's, if it is the width. An edge that isn't pinned falls where
 * align would put an only child, between the paddings. */
static void place_axis(float start, float size, const float inset[2],
		       const bool pinned[2], const float pad[2],
		       unsigned char mode, unsigned char align, float natural,
		       float least, const struct layout_node *limits, float *at,
		       float *length)
{
	bool loose = !pinned[0] && !pinned[1];
	float near = pinned[0] ? inset[0] : loose ? pad[0] : 0;
	float far = pinned[1] ? inset[1] : loose ? pad[1] : 0;
	float room = clamp0(size - near - far);

	if (mode == LAYOUT_FULL) {
		*length = size;
	} else if (mode == LAYOUT_AUTO && pinned[0] && pinned[1]) {
		*length = room;
	} else {
		*length = natural > room && least < natural ?
				  (least > room ? least : room) :
				  natural;
	}
	if (limits) {
		*length = layout_limit_w(limits, *length);
	}
	if (pinned[0]) {
		*at = start + near;
	} else if (pinned[1]) {
		*at = start + size - far - *length;
	} else {
		float spare = size - near - far - *length;
		*at = start + near +
		      (align == LAYOUT_CENTER ? spare / 2 :
		       align == LAYOUT_END    ? spare :
						0);
	}
}

/* As absolute in CSS, with every parent as relative. The parent comes first in
 * the array, so its own place is already known. */
static void arrange_absolute(struct layout_node *nodes, int i)
{
	struct layout_node *n = &nodes[i];
	const struct layout_node *p = &nodes[n->parent];
	bool row = p->dir == LAYOUT_ROW && !p->columns;
	bool bar = p->scroll && p->scroll->max > 0;

	for (int axis = 0; axis < 2; axis++) {
		bool across = axis == 0;
		int near = across ? LAYOUT_LEFT : LAYOUT_TOP;
		int far = across ? LAYOUT_RIGHT : LAYOUT_BOTTOM;
		const float inset[] = { n->inset[near], n->inset[far] };
		const float pad[] = { p->pad[near], p->pad[far] };
		const bool pinned[] = { n->pin >> near & 1, n->pin >> far & 1 };
		unsigned char align = p->columns && across ? LAYOUT_START :
				      p->columns || across != row ? p->items :
								    p->justify;

		if (across) {
			place_axis(p->x,
				   bar ? clamp0(p->width - SCROLL_GUTTER) :
					 p->width,
				   inset, pinned, pad, n->w_mode, align,
				   n->natural_w,
				   gives_way(n, true) ? n->min_w : n->natural_w,
				   n, &n->x, &n->width);
		} else {
			place_axis(p->y - (p->scroll ? p->scroll->offset : 0),
				   p->height, inset, pinned, pad, n->h_mode,
				   align, n->natural_h,
				   gives_way(n, false) ? 0 : n->natural_h, NULL,
				   &n->y, &n->height);
		}
	}
}

void layout_arrange(struct layout_node *nodes, int count, float x, float y,
		    float w, float h)
{
	if (count == 0) {
		return;
	}
	nodes[0].x = x;
	nodes[0].y = y;
	nodes[0].width = clamp0(w);
	nodes[0].height = clamp0(h);
	for (int i = 0; i < count; i++) {
		if (nodes[i].absolute) {
			arrange_absolute(nodes, i);
		}
		if (nodes[i].columns > 0) {
			arrange_grid(nodes, i);
		} else if (nodes[i].container) {
			arrange_children(nodes, i);
		}
	}
}
