/* Flex-style layout: see layout.h. Two loops over the node array and no
 * recursion. Overflow is allowed: when children don't fit, they stick out
 * rather than shrink, and sizes never go negative. */
#include "layout.h"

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
	};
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

void layout_measure(struct layout_node *nodes, int count)
{
	for (int i = count - 1; i >= 0; i--) {
		struct layout_node *n = &nodes[i];

		if (n->container) {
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
		}
		if (n->scroll && n->h_mode == LAYOUT_FIXED &&
		    n->natural_h > n->h)
			n->natural_w += SCROLL_GUTTER;
		if (n->w_mode == LAYOUT_FIXED) {
			n->natural_w = n->w;
		}
		if (n->h_mode == LAYOUT_FIXED) {
			n->natural_h = n->h;
		}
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
			k->width = main;
		} else {
			k->height = main;
		}
		used += main;
		grow_total += k->grow;
		kids++;
	}
	float free = content_main - used - (kids ? n->gap * (kids - 1) : 0);
	if (n->scroll) {
		n->scroll->max = clamp0(-free);
		if (n->scroll->offset > n->scroll->max)
			n->scroll->offset = n->scroll->max;
		cy -= n->scroll->offset;
		if (n->scroll->max > 0)
			content_cross = clamp0(cw - SCROLL_GUTTER);
	}
	if (kids == 0) {
		return;
	}

	/* Grow shares out the free space; what's left goes to justify. */
	if (free > 0 && grow_total > 0) {
		for (int c = n->first_child; c != LAYOUT_NONE;
		     c = nodes[c].next_sibling) {
			struct layout_node *k = &nodes[c];
			float extra = free * k->grow / grow_total;
			if (row) {
				k->width += extra;
			} else {
				k->height += extra;
			}
		}
		free = 0;
	}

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
		unsigned char cross_mode = row ? k->h_mode : k->w_mode;
		bool fill_cross = cross_mode == LAYOUT_FULL ||
				  (cross_mode == LAYOUT_AUTO &&
				   n->items == LAYOUT_STRETCH);
		float cross = fill_cross ? content_cross :
			      row	 ? k->natural_h :
					   k->natural_w;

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
		if (nodes[i].container) {
			arrange_children(nodes, i);
		}
	}
}
