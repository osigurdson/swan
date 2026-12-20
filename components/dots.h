#ifndef SWAN_DOTS_H
#define SWAN_DOTS_H

/* Physical pixels. Centre the grid and clip a single dot in tiny canvases. */
enum { DOT_SIZE = 2, DOT_PITCH = 3 };

static inline int dot_count(int span)
{
	return 1 + (span - DOT_SIZE) / DOT_PITCH;
}

static inline int dot_offset(int span, int count)
{
	return (span - ((count - 1) * DOT_PITCH + DOT_SIZE)) / 2;
}
#endif
