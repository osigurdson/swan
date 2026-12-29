/* SVG files: shapes, lines, colours and gradients, drawn at the size they are
 * shown at. It is a part of SVG: what else a file has in it is reported, not
 * guessed at. See svg_lacks for what that is.
 *
 * The file becomes a list of elements in the order that they are in it, each
 * with the index after its last child. svg_draw goes through them. A shape is
 * made into lines by path.c, those into edges, and svg_fill turns the edges
 * into pixels. A stroke is many small shapes, filled as one.
 *
 * Every app that shows a picture has this in it, so what isn't done for each
 * pixel or edge is made small rather than fast. */
#define _GNU_SOURCE
#include "svg.h"
#include "path.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* Steps to draw one, which is a few seconds. */
#ifndef SVG_MOST_WORK
#define SVG_MOST_WORK (2000 << 20)
#endif

enum {
    SVG_MOST_ELEMENTS = 200000,
    SVG_MOST_ATTRIBUTES = 2000000,
    SVG_MOST_DEPTH = 100,
    SVG_MOST_LINES = 1 << 19,    /* of one shape, of which half is used */
    SVG_MOST_EDGES = 1 << 21,    /* of one shape */
    SVG_MOST_LAYERS = 256 << 20, /* bytes, for opacity */
    SVG_MOST_STOPS = 64,         /* of a gradient */
    SVG_MOST_LINKS = 10,         /* from a gradient to another */
    SVG_ROWS = 16,               /* that a row of pixels is looked at in */
};

static const char svg_broken[] = "it is broken";
static const char svg_short[] = "it is cut short";
static const char svg_large[] = "it has too much in it";
static const char svg_memory[] = "out of memory";

/* What isn't drawn, or not as it should be. */
enum svg_lack {
    SVG_TEXT,
    SVG_IMAGE,
    SVG_USE,
    SVG_FOREIGN,
    SVG_NESTED,
    SVG_SHEET,
    SVG_CLIP,
    SVG_MASK,
    SVG_FILTER,
    SVG_PATTERN,
    SVG_DASHES,
    SVG_MARKER,
    SVG_BLEND,
    SVG_ANIMATION,
    SVG_EFFECT,
    SVG_ORDER,
    SVG_FOCUS,
    SVG_STOPS,
    SVG_COLOR,
    SVG_TRANSFORM,
    SVG_ENTITY,
    SVG_LACKS,
};
static const char *const svg_lacks[SVG_LACKS] = {
    [SVG_TEXT] = "text",
    [SVG_IMAGE] = "image",
    [SVG_USE] = "use",
    [SVG_FOREIGN] = "foreignObject",
    [SVG_NESTED] = "svg inside svg",
    [SVG_SHEET] = "style sheet",
    [SVG_CLIP] = "clip-path",
    [SVG_MASK] = "mask",
    [SVG_FILTER] = "filter",
    [SVG_PATTERN] = "pattern",
    [SVG_DASHES] = "stroke-dasharray",
    [SVG_MARKER] = "marker",
    [SVG_BLEND] = "mix-blend-mode",
    [SVG_ANIMATION] = "animation",
    [SVG_EFFECT] = "vector-effect",
    [SVG_ORDER] = "paint-order",
    [SVG_FOCUS] = "gradient fr",
    [SVG_STOPS] = "gradient of over 64 stops",
    [SVG_COLOR] = "one of its colours",
    [SVG_TRANSFORM] = "one of its transforms",
    [SVG_ENTITY] = "entity",
};

SMALL const char *sw__svg_lack(int i) {
    return i < SVG_LACKS ? svg_lacks[i] : NULL;
}

/* The elements that mean something here. */
enum svg_kind {
    SVG_OTHER, /* nothing in it is drawn */
    SVG_ROOT,
    SVG_GROUP,
    SVG_SWITCH, /* only the first in it that can be drawn is */
    SVG_PATH,
    SVG_RECT,
    SVG_CIRCLE,
    SVG_ELLIPSE,
    SVG_LINE,
    SVG_POLYLINE,
    SVG_POLYGON,
    SVG_LINEAR,
    SVG_RADIAL,
    SVG_STOP,
    SVG_UNDRAWN, /* and on: one for each svg_lack, to report */
};
static const struct {
    char name[17];
    unsigned char kind;
} svg_kinds[] = {
    { "svg", SVG_ROOT },
    { "g", SVG_GROUP },
    { "a", SVG_GROUP },
    { "switch", SVG_SWITCH },
    { "path", SVG_PATH },
    { "rect", SVG_RECT },
    { "circle", SVG_CIRCLE },
    { "ellipse", SVG_ELLIPSE },
    { "line", SVG_LINE },
    { "polyline", SVG_POLYLINE },
    { "polygon", SVG_POLYGON },
    { "linearGradient", SVG_LINEAR },
    { "radialGradient", SVG_RADIAL },
    { "stop", SVG_STOP },
    { "text", SVG_UNDRAWN + SVG_TEXT },
    { "image", SVG_UNDRAWN + SVG_IMAGE },
    { "use", SVG_UNDRAWN + SVG_USE },
    { "foreignObject", SVG_UNDRAWN + SVG_FOREIGN },
    { "animate", SVG_UNDRAWN + SVG_ANIMATION },
    { "animateTransform", SVG_UNDRAWN + SVG_ANIMATION },
    { "animateMotion", SVG_UNDRAWN + SVG_ANIMATION },
    { "set", SVG_UNDRAWN + SVG_ANIMATION },
};

struct svg_attribute {
    char *name, *value;
};
struct svg_element {
    const char *name;
    int first, count; /* its attributes */
    int end;          /* the index after its last child */
    enum svg_kind kind;
};

struct svg_id {
    const char *id;
    int element;
};

/* x to a * x + c * y + e, and y to b * x + d * y + f. */
struct svg_matrix {
    float a, b, c, d, e, f;
};

struct svg_edge {
    float x, slope, top, bottom; /* x is where it is at top */
    float now;                   /* and on the row that is being filled */
    int winding;
};

struct svg {
    char *text; /* the file, with a 0 after each name and value */
    size_t size;
    struct svg_element *elements;
    struct svg_attribute *attributes;
    int count, room, attribute_count, attribute_room;
    struct svg_id *ids;
    int id_count;
    float width, height;    /* what the numbers in it are out of */
    struct svg_matrix view; /* from those to 0, 0, width, height */
    const char *wrong;
    unsigned lacks;
    int work;
    /* Drawing. */
    int w, h;
    /* The picture, and those that are drawn on their own to go on it with an
     * opacity, one in the other. They stay for the next, all clear. */
    struct svg_layer {
        uint32_t *pixels;   /* colours are multiplied by their alpha */
        int x0, y0, x1, y1; /* what isn't clear is inside this */
    } layers[SVG_MOST_DEPTH + 2];
    int layer;
    struct path_pen pen;
    struct svg_edge *edges;
    int edge_count, edge_room;
    float *cover; /* for a row of pixels */
};

SMALL static bool svg_fail(struct svg *svg, const char *wrong) {
    if (!svg->wrong)
        svg->wrong = wrong;
    return false;
}

/* Everything that takes time counts here, so that a small file can't keep us
 * busy for ever. */
SMALL static bool svg_spend(struct svg *svg, int64_t steps) {
    if (svg->wrong)
        return false;
    if (steps > svg->work)
        return svg_fail(svg, svg_large);
    svg->work -= (int)steps;
    return true;
}

/* Reading the file. */

static bool svg_space(char c) {
    return c == ' ' || (c >= '\t' && c <= '\r');
}

SMALL static char *svg_skip(char *p) {
    while (svg_space(*p))
        p++;
    return p;
}

/* Room for one more in a list, up to most. */
SMALL static bool svg_grow(struct svg *svg, void *list, int count, int *room,
                           size_t size, int most) {
    void **items = list;
    if (count < *room)
        return true;
    if (count >= most)
        return svg_fail(svg, svg_large);
    int more = *room ? *room * 2 : 256;
    void *p = realloc(*items, (size_t)more * size);
    if (!p)
        return svg_fail(svg, svg_memory);
    *items = p;
    *room = more;
    return true;
}

SMALL static bool svg_attribute(struct svg *svg, char *name, char *value) {
    if (!svg_grow(svg, &svg->attributes, svg->attribute_count,
                  &svg->attribute_room, sizeof *svg->attributes,
                  SVG_MOST_ATTRIBUTES))
        return false;
    svg->attributes[svg->attribute_count++] =
        (struct svg_attribute){ name, value };
    return true;
}

/* style="fill:red;stroke:none" is the same as fill="red" stroke="none", but
 * wins, so it goes after them. */
SMALL static bool svg_inline_style(struct svg *svg, char *p) {
    while (*(p = svg_skip(p))) {
        char *name = p, *end = p + strcspn(p, ";");
        char *colon = memchr(p, ':', (size_t)(end - p));
        p = *end ? end + 1 : end;
        *end = 0;
        if (!colon)
            continue;
        char *value = svg_skip(colon + 1);
        for (char *c = colon; c > name && svg_space(c[-1]);)
            *--c = 0;
        *colon = 0;
        value[strcspn(value, "!")] = 0; /* !important */
        if (!svg_attribute(svg, name, value))
            return false;
    }
    return true;
}

/* p is at the name in a tag. Returns what is after the tag. */
SMALL static char *svg_tag(struct svg *svg, char *p, bool *empty) {
    char *name = p, *name_end = p += strcspn(p, " \t\r\n\f\v/>"), *style = NULL;
    struct svg_element *e = &svg->elements[svg->count];

    if (p == name)
        return NULL;
    *e = (struct svg_element){ .first = svg->attribute_count };
    for (;;) {
        p = svg_skip(p);
        if (*p == '>' || (*p == '/' && p[1] == '>'))
            break;
        char *what = p, *what_end = p += strcspn(p, " \t\r\n\f\v=/><\"'");
        p = svg_skip(p);
        if (what_end == what || *p != '=')
            return NULL;
        p = svg_skip(p + 1);
        char quote = *p, *value = p + 1;
        if (quote != '"' && quote != '\'')
            return NULL;
        p = strchr(value, quote);
        if (!p)
            return NULL;
        *what_end = *p++ = 0;
        /* Text can have &amp; and the like in it, but nothing else means to. */
        const char *mark =
            strncmp(what, "xmlns", 5) ? strchr(value, '&') : NULL;
        if (mark && strncmp(mark, "&#", 2) && strncmp(mark, "&amp;", 5) &&
            strncmp(mark, "&quot;", 6) && strncmp(mark, "&lt;", 4) &&
            strncmp(mark, "&gt;", 4) && strncmp(mark, "&apos;", 6))
            svg->lacks |= 1u << SVG_ENTITY;
        if (!strcmp(what, "style"))
            style = value;
        else if (!svg_attribute(svg, what, svg_skip(value)))
            return NULL;
    }
    *empty = *p == '/';
    p += *empty ? 2 : 1;
    *name_end = 0;
    if (style && !svg_inline_style(svg, style))
        return NULL;
    e->count = svg->attribute_count - e->first;
    e->name = name;
    if (!strncmp(name, "svg:", 4))
        name += 4;
    for (size_t i = 0; i < sizeof svg_kinds / sizeof *svg_kinds; i++)
        if (!strcmp(name, svg_kinds[i].name))
            e->kind = svg_kinds[i].kind;
    /* What a sheet would change isn't known without reading it. */
    if (!*empty && !strcmp(name, "style")) {
        char *end = strstr(p, "</");
        if (end && memchr(p, '{', (size_t)(end - p)))
            svg->lacks |= 1u << SVG_SHEET;
    }
    if (!*empty && (!strcmp(name, "style") || !strcmp(name, "script")))
        p = strstr(p, "</");
    return p;
}

SMALL static char *svg_after(char *p, const char *what) {
    p = strstr(p, what);
    return p ? p + strlen(what) : NULL;
}

/* With root_only, up to the end of the first tag. */
SMALL static bool svg_parse(struct svg *svg, const unsigned char *bytes,
                            size_t size, bool root_only) {
    int open[SVG_MOST_DEPTH], depth = 0;

    if (memchr(bytes, 0, size))
        return svg_fail(svg, svg_broken);
    svg->text = malloc(size + 1);
    if (!svg->text)
        return svg_fail(svg, svg_memory);
    memcpy(svg->text, bytes, size);
    svg->text[size] = 0;
    svg->size = size;
    for (char *p = svg->text;;) {
        if (!p || !(p = strchr(p, '<')))
            return svg_fail(svg, svg_short);
        if (!strncmp(p, "<!--", 4)) {
            p = svg_after(p + 4, "-->");
        } else if (!strncmp(p, "<![CDATA[", 9)) {
            p = svg_after(p, "]]>");
        } else if (p[1] == '?') {
            p = svg_after(p, "?>");
        } else if (p[1] == '!') {
            p += strcspn(p, "[>"); /* a DOCTYPE, with a list in [] or not */
            p = *p == '[' ? svg_after(p, "]") : p;
            p = p ? svg_after(p, ">") : NULL;
        } else if (p[1] == '/') {
            if (!depth)
                return svg_fail(svg, svg_broken);
            struct svg_element *e = &svg->elements[open[--depth]];
            size_t len = strlen(e->name);
            p += 2;
            if (strncmp(p, e->name, len))
                return svg_fail(svg, svg_broken);
            p = svg_skip(p + len);
            if (*p != '>')
                return svg_fail(svg, *p ? svg_broken : svg_short);
            e->end = svg->count;
            if (!depth)
                return true;
        } else {
            bool empty;
            if (!svg_grow(svg, &svg->elements, svg->count, &svg->room,
                          sizeof *svg->elements, SVG_MOST_ELEMENTS))
                return false;
            p = svg_tag(svg, p + 1, &empty);
            if (!p)
                return svg_fail(svg, svg_broken);
            if (!svg->count && svg->elements[0].kind != SVG_ROOT)
                return svg_fail(svg, "it isn't a PNG, a JPEG or an SVG");
            if (empty)
                svg->elements[svg->count].end = svg->count + 1;
            else if (depth == SVG_MOST_DEPTH)
                return svg_fail(svg, svg_large);
            else
                open[depth++] = svg->count;
            svg->count++;
            if (root_only || !depth)
                return true;
        }
    }
}

SMALL static const char *svg_get(const struct svg *svg, int element,
                                 const char *name) {
    const struct svg_element *e = &svg->elements[element];
    for (int i = e->first + e->count - 1; i >= e->first; i--)
        if (!strcmp(svg->attributes[i].name, name))
            return svg->attributes[i].value;
    return NULL;
}

/* 12, 12px, 9pt or 50%, which is of whole. */
SMALL static float svg_length(const char *text, float whole, float otherwise) {
    static const struct {
        char name[3];
        float px;
    } units[] = {
        { "px", 1 },          { "pt", 4 / 3.0f },   { "pc", 16 },
        { "mm", 96 / 25.4f }, { "cm", 96 / 2.54f }, { "in", 96 },
        { "em", 16 },         { "ex", 8 },
    };
    float n;
    if (!text || !path_number(&text, &n))
        return otherwise;
    if (*text == '%')
        return n * whole / 100;
    for (size_t i = 0; i < sizeof units / sizeof *units; i++)
        if (!strncasecmp(text, units[i].name, 2))
            return n * units[i].px;
    return n;
}

/* What fill="url(#id)" and href="#id" can mean. They are looked up often. */
SMALL static bool svg_list_ids(struct svg *svg) {
    int room = 0;
    for (int i = 0; i < svg->count; i++) {
        const struct svg_element *e = &svg->elements[i];
        const char *id = NULL;
        if (e->kind == SVG_LINEAR || e->kind == SVG_RADIAL ||
            (!e->kind && !strcmp(e->name, "pattern")))
            id = svg_get(svg, i, "id");
        if (!id)
            continue;
        if (!svg_grow(svg, &svg->ids, svg->id_count, &room, sizeof *svg->ids,
                      SVG_MOST_ELEMENTS))
            return false;
        svg->ids[svg->id_count++] = (struct svg_id){ id, i };
    }
    return true;
}

/* The element with this id, or -1. */
SMALL static int svg_find(struct svg *svg, const char *id, size_t len) {
    if (svg_spend(svg, svg->id_count * (int64_t)(1 + len / 8)))
        for (int i = 0; i < svg->id_count; i++)
            if (!strncmp(svg->ids[i].id, id, len) && !svg->ids[i].id[len])
                return svg->ids[i].element;
    return -1;
}

SMALL static bool svg_numbers(const char **text, float *n, int count) {
    for (int i = 0; i < count; i++)
        if (!path_number(text, &n[i]))
            return false;
    return true;
}

/* Its size, and how the numbers in it fit there. */
SMALL static bool svg_measure(struct svg *svg, float *width, float *height) {
    const char *box = svg_get(svg, 0, "viewBox");
    const char *wide = svg_get(svg, 0, "width");
    const char *high = svg_get(svg, 0, "height");
    const char *fit = svg_get(svg, 0, "preserveAspectRatio");
    float b[4] = { 0 };
    bool boxed = box && svg_numbers(&box, b, 4) && b[2] > 0 && b[3] > 0;
    /* A percentage is of the page, so it says nothing here. */
    float w = wide && !strchr(wide, '%') ? svg_length(wide, 0, 0) : 0;
    float h = high && !strchr(high, '%') ? svg_length(high, 0, 0) : 0;

    if (boxed && !(w > 0))
        w = h > 0 ? h * b[2] / b[3] : b[2];
    if (boxed && !(h > 0))
        h = w * b[3] / b[2];
    if (!(w > 0) || !(h > 0))
        return svg_fail(svg, "it doesn't say how large it is");
    float most = fmaxf(w, h), least = fminf(w, h);
    if (!isfinite(most) || !(least >= most / 10000))
        return svg_fail(svg, "its size is out of bounds");
    svg->width = boxed ? b[2] : w;
    svg->height = boxed ? b[3] : h;
    /* The size that others see, which no number needs to be in the bounds of.
     */
    float smaller = most > PICTURE_MOST_SIDE ? PICTURE_MOST_SIDE / most : 1;
    *width = w *= smaller;
    *height = h *= smaller;

    float x = w / svg->width, y = h / svg->height, across = 0.5f, down = 0.5f;
    if (!fit || strncmp(fit, "none", 4)) {
        const char *min = fit ? strstr(fit, "xM") : NULL;
        x = y = fit && strstr(fit, "slice") ? fmaxf(x, y) : fminf(x, y);
        if (min && strlen(min) >= 8) {
            across = min[3] == 'n' ? 0 : min[3] == 'x' ? 1 : 0.5f;
            down = min[7] == 'n' ? 0 : min[7] == 'x' ? 1 : 0.5f;
        }
    }
    svg->view = (struct svg_matrix){
        x,
        0,
        0,
        y,
        (w - svg->width * x) * across - b[0] * x,
        (h - svg->height * y) * down - b[1] * y,
    };
    return true;
}

/* Matrices. */

/* First by, then m. */
SMALL static struct svg_matrix svg_times(struct svg_matrix m,
                                         struct svg_matrix by) {
    return (struct svg_matrix){
        m.a * by.a + m.c * by.b,       m.b * by.a + m.d * by.b,
        m.a * by.c + m.c * by.d,       m.b * by.c + m.d * by.d,
        m.a * by.e + m.c * by.f + m.e, m.b * by.e + m.d * by.f + m.f,
    };
}

static struct path_point svg_place(const struct svg_matrix *m, float x,
                                   float y) {
    return (struct path_point){ m->a * x + m->c * y + m->e,
                                m->b * x + m->d * y + m->f };
}

SMALL static bool svg_invert(struct svg_matrix *m) {
    struct svg_matrix o = *m;
    float by = o.a * o.d - o.b * o.c;
    if (by == 0 || !isfinite(1 / by))
        return false;
    *m = (struct svg_matrix){
        o.d / by,
        -o.b / by,
        -o.c / by,
        o.a / by,
        (o.c * o.f - o.d * o.e) / by,
        (o.b * o.e - o.a * o.f) / by,
    };
    return true;
}

SMALL static struct svg_matrix
svg_transform(struct svg *svg, struct svg_matrix m, const char *p) {
    static const struct {
        char name[11];
        unsigned char least, most;
    } kinds[] = { { "matrix(", 6, 6 }, { "translate(", 1, 2 },
                  { "scale(", 1, 2 },  { "rotate(", 1, 3 },
                  { "skewX(", 1, 1 },  { "skewY(", 1, 1 } };

    while (*(p += strspn(p, " ,\t\r\n\f\v")) && svg_spend(svg, 1)) {
        float n[6] = { 0 };
        size_t kind = 0, most = sizeof kinds / sizeof *kinds;
        int count = 0;
        if (!strncmp(p, "none", 4))
            break;
        while (kind < most &&
               strncmp(p, kinds[kind].name, strlen(kinds[kind].name)))
            kind++;
        if (kind < most) {
            p += strlen(kinds[kind].name);
            while (count < kinds[kind].most && path_number(&p, &n[count])) {
                /* Units come from a style. These are what it is in anyway,
                 * and any other ends the loop, and then the list. */
                p += !strncmp(p, "px", 2) ? 2 : !strncmp(p, "deg", 3) ? 3 : 0;
                count++;
            }
            p += strspn(p, " ,\t\r\n\f\v");
        }
        if (kind == most || count < kinds[kind].least || *p++ != ')') {
            svg->lacks |= 1u << SVG_TRANSFORM;
            break;
        }
        float angle = n[0] * 3.14159265f / 180;
        struct svg_matrix by = { 1, 0, 0, 1, 0, 0 };
        switch (kind) {
        case 0:
            by = (struct svg_matrix){ n[0], n[1], n[2], n[3], n[4], n[5] };
            break;
        case 1:
            by.e = n[0];
            by.f = n[1];
            break;
        case 2:
            by.a = n[0];
            by.d = count > 1 ? n[1] : n[0];
            break;
        case 3:
            by.a = by.d = cosf(angle);
            by.b = sinf(angle);
            by.c = -by.b;
            by.e = n[1] - by.a * n[1] - by.c * n[2];
            by.f = n[2] - by.b * n[1] - by.d * n[2];
            break;
        case 4:
            by.c = tanf(angle);
            break;
        default:
            by.b = tanf(angle);
        }
        m = svg_times(m, by);
    }
    return m;
}

/* Colours. */

static const char svg_colors[] =
    "aliceblue#f0f8ff antiquewhite#faebd7 aqua#00ffff aquamarine#7fffd4 "
    "azure#f0ffff beige#f5f5dc bisque#ffe4c4 black#000000 "
    "blanchedalmond#ffebcd blue#0000ff blueviolet#8a2be2 brown#a52a2a "
    "burlywood#deb887 cadetblue#5f9ea0 chartreuse#7fff00 chocolate#d2691e "
    "coral#ff7f50 cornflowerblue#6495ed cornsilk#fff8dc crimson#dc143c "
    "cyan#00ffff darkblue#00008b darkcyan#008b8b darkgoldenrod#b8860b "
    "darkgray#a9a9a9 darkgreen#006400 darkgrey#a9a9a9 darkkhaki#bdb76b "
    "darkmagenta#8b008b darkolivegreen#556b2f darkorange#ff8c00 "
    "darkorchid#9932cc darkred#8b0000 darksalmon#e9967a "
    "darkseagreen#8fbc8f darkslateblue#483d8b darkslategray#2f4f4f "
    "darkslategrey#2f4f4f darkturquoise#00ced1 darkviolet#9400d3 "
    "deeppink#ff1493 deepskyblue#00bfff dimgray#696969 dimgrey#696969 "
    "dodgerblue#1e90ff firebrick#b22222 floralwhite#fffaf0 "
    "forestgreen#228b22 fuchsia#ff00ff gainsboro#dcdcdc ghostwhite#f8f8ff "
    "gold#ffd700 goldenrod#daa520 gray#808080 green#008000 "
    "greenyellow#adff2f grey#808080 honeydew#f0fff0 hotpink#ff69b4 "
    "indianred#cd5c5c indigo#4b0082 ivory#fffff0 khaki#f0e68c "
    "lavender#e6e6fa lavenderblush#fff0f5 lawngreen#7cfc00 "
    "lemonchiffon#fffacd lightblue#add8e6 lightcoral#f08080 "
    "lightcyan#e0ffff lightgoldenrodyellow#fafad2 lightgray#d3d3d3 "
    "lightgreen#90ee90 lightgrey#d3d3d3 lightpink#ffb6c1 "
    "lightsalmon#ffa07a lightseagreen#20b2aa lightskyblue#87cefa "
    "lightslategray#778899 lightslategrey#778899 lightsteelblue#b0c4de "
    "lightyellow#ffffe0 lime#00ff00 limegreen#32cd32 linen#faf0e6 "
    "magenta#ff00ff maroon#800000 mediumaquamarine#66cdaa "
    "mediumblue#0000cd mediumorchid#ba55d3 mediumpurple#9370db "
    "mediumseagreen#3cb371 mediumslateblue#7b68ee mediumspringgreen#00fa9a "
    "mediumturquoise#48d1cc mediumvioletred#c71585 midnightblue#191970 "
    "mintcream#f5fffa mistyrose#ffe4e1 moccasin#ffe4b5 navajowhite#ffdead "
    "navy#000080 oldlace#fdf5e6 olive#808000 olivedrab#6b8e23 "
    "orange#ffa500 orangered#ff4500 orchid#da70d6 palegoldenrod#eee8aa "
    "palegreen#98fb98 paleturquoise#afeeee palevioletred#db7093 "
    "papayawhip#ffefd5 peachpuff#ffdab9 peru#cd853f pink#ffc0cb "
    "plum#dda0dd powderblue#b0e0e6 purple#800080 rebeccapurple#663399 "
    "red#ff0000 rosybrown#bc8f8f royalblue#4169e1 saddlebrown#8b4513 "
    "salmon#fa8072 sandybrown#f4a460 seagreen#2e8b57 seashell#fff5ee "
    "sienna#a0522d silver#c0c0c0 skyblue#87ceeb slateblue#6a5acd "
    "slategray#708090 slategrey#708090 snow#fffafa springgreen#00ff7f "
    "steelblue#4682b4 tan#d2b48c teal#008080 thistle#d8bfd8 tomato#ff6347 "
    "turquoise#40e0d0 violet#ee82ee wheat#f5deb3 white#ffffff "
    "whitesmoke#f5f5f5 yellow#ffff00 yellowgreen#9acd32 ";

/* 0xAARRGGBB. False if it isn't a colour that is known here. */
SMALL static bool svg_color(const char *p, uint32_t *color) {
    char name[24];
    size_t len = strcspn(p, " \t\r\n\f\v,");

    if (*p == '#') {
        uint32_t n = 0;
        size_t digits = strspn(p + 1, "0123456789abcdefABCDEF");
        bool brief = digits == 3 || digits == 4;
        if (digits + 1 != len || (!brief && digits != 6 && digits != 8))
            return false;
        for (size_t i = 1; i <= digits; i++) {
            uint32_t digit =
                (uint32_t)(p[i] <= '9' ? p[i] - '0' : (p[i] | 32) - 'a' + 10);
            n = n << 4 | digit;
            if (brief)
                n = n << 4 | digit;
        }
        *color = digits % 4 ? n | 0xff000000 : n >> 8 | n << 24;
        return true;
    }
    if (!strncasecmp(p, "rgb", 3)) {
        float n[4] = { 0, 0, 0, 1 };
        p += 3 + ((p[3] | 32) == 'a');
        if (*p++ != '(')
            return false;
        for (int i = 0; i < 4; i++) {
            p += strspn(p, " ,/");
            if (*p == ')' && i == 3)
                break;
            if (!path_number(&p, &n[i]))
                return false;
            if (*p == '%') {
                n[i] *= i < 3 ? 2.55f : 0.01f;
                p++;
            }
        }
        if (p[strspn(p, " ")] != ')')
            return false;
        *color = (uint32_t)(fminf(fmaxf(n[3], 0), 1) * 255 + 0.5f) << 24;
        for (int i = 0; i < 3; i++)
            *color |= (uint32_t)(fminf(fmaxf(n[i], 0), 255) + 0.5f)
                      << (16 - 8 * i);
        return true;
    }
    if (!len || len >= sizeof name - 1)
        return false;
    for (size_t i = 0; i < len; i++)
        name[i] = (char)(p[i] | 32);
    if (len == 11 && !memcmp(name, "transparent", 11)) {
        *color = 0;
        return true;
    }
    for (const char *c = svg_colors; *c; c += strcspn(c, " ") + 1) {
        if (strncmp(c, name, len) || c[len] != '#')
            continue;
        *color = 0xff000000 | (uint32_t)strtoul(c + len + 1, NULL, 16);
        return true;
    }
    return false;
}

/* What a shape is filled with: nothing, a colour, or a gradient. */
struct svg_paint {
    enum { SVG_NONE, SVG_PLAIN, SVG_CURRENT, SVG_GRADIENT } kind;
    uint32_t color;
    int gradient; /* its element */
};

/* What is inside an element has these too. */
struct svg_style {
    struct svg_matrix matrix;
    struct svg_paint fill, stroke;
    float fill_opacity, stroke_opacity, width, miter;
    uint32_t color;
    enum { SVG_MITER, SVG_ROUND, SVG_BEVEL } join;
    enum { SVG_BUTT, SVG_ROUND_CAP, SVG_SQUARE } cap;
    bool evenodd, hidden;
};
/* And these are only the element's own. */
struct svg_own {
    const char *transform;
    float opacity;
    bool none;
    unsigned lacks;
};

SMALL static struct svg_paint svg_paint(struct svg *svg, const char *p,
                                        struct svg_paint before,
                                        unsigned *lacks) {
    struct svg_paint paint = { 0 };

    if (!strncasecmp(p, "none", 4))
        return paint;
    if (!strncasecmp(p, "currentcolor", 12)) {
        paint.kind = SVG_CURRENT;
        return paint;
    }
    if (!strncmp(p, "url(", 4)) {
        const char *id = p + 4 + strspn(p + 4, "\"' ");
        size_t len = strcspn(id, "\"') ");
        const char *end = strchr(id, ')');
        int found = *id == '#' ? svg_find(svg, id + 1, len - 1) : -1;
        if (found >= 0 && !svg->elements[found].kind)
            *lacks |= 1u << SVG_PATTERN;
        else if (found >= 0)
            paint = (struct svg_paint){ SVG_GRADIENT, 0, found };
        if (found >= 0)
            return paint;
        /* It isn't there: the colour after it, or nothing. */
        p = end ? end + 1 + strspn(end + 1, " ") : "";
        if (!*p)
            return paint;
    }
    if (!strncasecmp(p, "none", 4))
        return paint;
    if (!svg_color(p, &paint.color)) {
        *lacks |= 1u << SVG_COLOR;
        return before;
    }
    paint.kind = SVG_PLAIN;
    return paint;
}

SMALL static float svg_part(const char *value) {
    return fminf(fmaxf(svg_length(value, 1, 1), 0), 1);
}

SMALL static float svg_diagonal(const struct svg *svg) {
    return hypotf(svg->width, svg->height) * 0.70710678f;
}

SMALL static void svg_property(struct svg *svg, struct svg_style *s,
                               struct svg_own *own, const char *name,
                               const char *value) {
    static const struct {
        char name[17];
        unsigned char lack;
    } others[] = {
        { "clip-path", SVG_CLIP },       { "mask", SVG_MASK },
        { "filter", SVG_FILTER },        { "stroke-dasharray", SVG_DASHES },
        { "marker", SVG_MARKER },        { "marker-start", SVG_MARKER },
        { "marker-mid", SVG_MARKER },    { "marker-end", SVG_MARKER },
        { "mix-blend-mode", SVG_BLEND }, { "vector-effect", SVG_EFFECT },
        { "paint-order", SVG_ORDER },
    };

    if (!strncmp(value, "inherit", 7))
        return;
#define SVG_IS(what) (!strcmp(name, what))
    if (SVG_IS("fill")) {
        s->fill = svg_paint(svg, value, s->fill, &own->lacks);
    } else if (SVG_IS("stroke")) {
        s->stroke = svg_paint(svg, value, s->stroke, &own->lacks);
    } else if (SVG_IS("color")) {
        if (strncasecmp(value, "currentcolor", 12) &&
            !svg_color(value, &s->color))
            own->lacks |= 1u << SVG_COLOR;
    } else if (SVG_IS("fill-opacity")) {
        s->fill_opacity = svg_part(value);
    } else if (SVG_IS("stroke-opacity")) {
        s->stroke_opacity = svg_part(value);
    } else if (SVG_IS("opacity")) {
        own->opacity = svg_part(value);
    } else if (SVG_IS("fill-rule")) {
        s->evenodd = *value == 'e';
    } else if (SVG_IS("stroke-width")) {
        s->width = svg_length(value, svg_diagonal(svg), s->width);
    } else if (SVG_IS("stroke-miterlimit")) {
        s->miter = svg_length(value, 0, s->miter);
    } else if (SVG_IS("stroke-linejoin")) {
        s->join = *value == 'r'   ? SVG_ROUND
                  : *value == 'b' ? SVG_BEVEL
                                  : SVG_MITER;
    } else if (SVG_IS("stroke-linecap")) {
        s->cap = *value == 'r'   ? SVG_ROUND_CAP
                 : *value == 's' ? SVG_SQUARE
                                 : SVG_BUTT;
    } else if (SVG_IS("transform")) {
        own->transform = value;
    } else if (SVG_IS("display")) {
        own->none = !strncmp(value, "none", 4);
    } else if (SVG_IS("visibility")) {
        s->hidden = *value != 'v';
    } else {
        for (size_t i = 0; i < sizeof others / sizeof *others; i++)
            if (SVG_IS(others[i].name) && *value && strncmp(value, "none", 4) &&
                strncmp(value, "normal", 6))
                own->lacks |= 1u << others[i].lack;
    }
#undef SVG_IS
}

/* Gradients. */

/* A paint as svg_fill needs it: the colour at any pixel. */
struct svg_brush {
    uint32_t color; /* the only one, without stops */
    float alpha;
    int count;
    bool radial;
    enum { SVG_PAD, SVG_REPEAT, SVG_REFLECT } spread;
    struct svg_matrix from; /* pixels to the gradient's own */
    float x, y, dx, dy; /* from there to there, or the focus to the centre */
    float k;            /* 1 / length^2, or length^2 - radius^2 */
    float offsets[SVG_MOST_STOPS];
    uint32_t colors[SVG_MOST_STOPS];
};

/* An attribute of a gradient, or of those it links to. */
SMALL static const char *svg_linked(const struct svg *svg, const int *links,
                                    int count, const char *name) {
    const char *value = NULL;
    for (int i = 0; i < count && !value; i++)
        value = svg_get(svg, links[i], name);
    return value;
}

SMALL static void svg_stops(struct svg *svg, int gradient, uint32_t current,
                            struct svg_brush *brush) {
    const struct svg_element *all = svg->elements;
    float last = 0;

    for (int i = gradient + 1; i < all[gradient].end; i = all[i].end) {
        const char *color = svg_get(svg, i, "stop-color");
        const char *opacity = svg_get(svg, i, "stop-opacity");
        uint32_t c = 0xff000000;
        if (all[i].kind != SVG_STOP || !svg_spend(svg, all[i].count + 1))
            continue;
        if (brush->count == SVG_MOST_STOPS) {
            svg->lacks |= 1u << SVG_STOPS;
            return;
        }
        if (color && !strncasecmp(color, "currentcolor", 12))
            c = current;
        else if (color && !svg_color(color, &c))
            svg->lacks |= 1u << SVG_COLOR;
        if (opacity)
            c = (c & 0xffffff) |
                (uint32_t)((float)(c >> 24) * svg_part(opacity) + 0.5f) << 24;
        last =
            fmaxf(last, fminf(svg_length(svg_get(svg, i, "offset"), 1, 0), 1));
        brush->offsets[brush->count] = last;
        brush->colors[brush->count++] = c;
    }
}

/* False if it paints nothing. box is of the shape, in its own numbers. */
SMALL static bool svg_gradient(struct svg *svg, int gradient,
                               const struct svg_style *s, const float *box,
                               struct svg_brush *brush) {
    int links[SVG_MOST_LINKS], count = 0;

    for (int next = gradient; next >= 0 && count < SVG_MOST_LINKS;) {
        /* All of its text may be read again for each shape. */
        const struct svg_element *e = &svg->elements[next];
        const char *end = e->end < svg->count ? svg->elements[e->end].name
                                              : svg->text + svg->size;
        if (!e->kind || !svg_spend(svg, 2 * (end - e->name)))
            break;
        links[count++] = next;
        const char *href = svg_get(svg, next, "href");
        if (!href)
            href = svg_get(svg, next, "xlink:href");
        next = href && *href == '#' ? svg_find(svg, href + 1, strlen(href + 1))
                                    : -1;
    }
    for (int i = 0; i < count && !brush->count; i++)
        svg_stops(svg, links[i], s->color, brush);
    if (!brush->count)
        return false;

#define SVG_GET(name) svg_linked(svg, links, count, name)
    const char *units = SVG_GET("gradientUnits");
    const char *transform = SVG_GET("gradientTransform");
    const char *spread = SVG_GET("spreadMethod");
    bool own = units && !strcmp(units, "userSpaceOnUse");
    float w = own ? svg->width : 1, h = own ? svg->height : 1;
    struct svg_matrix m = s->matrix;

    if (!own) {
        if (!(box[2] > box[0]) || !(box[3] > box[1]))
            return false;
        m = svg_times(m,
                      (struct svg_matrix){ box[2] - box[0], 0, 0,
                                           box[3] - box[1], box[0], box[1] });
    }
    if (transform)
        m = svg_transform(svg, m, transform);
    if (!svg_invert(&m))
        return false;
    brush->from = m;
    brush->spread = !spread            ? SVG_PAD
                    : spread[2] == 'p' ? SVG_REPEAT
                    : spread[2] == 'f' ? SVG_REFLECT
                                       : SVG_PAD;
    brush->radial = svg->elements[gradient].kind == SVG_RADIAL;
    if (brush->radial) {
        float whole = own ? svg_diagonal(svg) : 1;
        float x = svg_length(SVG_GET("cx"), w, w / 2);
        float y = svg_length(SVG_GET("cy"), h, h / 2);
        float r = svg_length(SVG_GET("r"), whole, whole / 2);
        brush->x = svg_length(SVG_GET("fx"), w, x);
        brush->y = svg_length(SVG_GET("fy"), h, y);
        brush->dx = x - brush->x;
        brush->dy = y - brush->y;
        if (svg_length(SVG_GET("fr"), whole, 0) > 0)
            svg->lacks |= 1u << SVG_FOCUS;
        /* A focus outside the circle is put on its edge, and just inside. */
        float off = hypotf(brush->dx, brush->dy), most = r * 0.999f;
        if (off > most && r > 0) {
            brush->dx *= most / off;
            brush->dy *= most / off;
            brush->x = x - brush->dx;
            brush->y = y - brush->dy;
        }
        brush->k = brush->dx * brush->dx + brush->dy * brush->dy - r * r;
        if (r > 0)
            return true;
    } else {
        brush->x = svg_length(SVG_GET("x1"), w, 0);
        brush->y = svg_length(SVG_GET("y1"), h, 0);
        brush->dx = svg_length(SVG_GET("x2"), w, w) - brush->x;
        brush->dy = svg_length(SVG_GET("y2"), h, 0) - brush->y;
        float length2 = brush->dx * brush->dx + brush->dy * brush->dy;
        brush->k = 1 / length2;
        if (length2 > 0)
            return true;
    }
#undef SVG_GET
    /* No room for it, so only its last colour. */
    brush->color = brush->colors[brush->count - 1];
    brush->count = 0;
    return true;
}

static uint32_t svg_mix(uint32_t a, uint32_t b, float t) {
    uint32_t c = 0;
    for (int shift = 0; shift < 32; shift += 8) {
        float from = (float)(a >> shift & 255), to = (float)(b >> shift & 255);
        c |= (uint32_t)(from + (to - from) * t + 0.5f) << shift;
    }
    return c;
}

static uint32_t svg_gradient_at(const struct svg_brush *brush, int px, int py) {
    struct path_point p =
        svg_place(&brush->from, (float)px + 0.5f, (float)py + 0.5f);
    float x = p.x - brush->x, y = p.y - brush->y;
    float along = x * brush->dx + y * brush->dy, t;

    if (brush->radial) {
        float far = x * x + y * y;
        float root = sqrtf(fmaxf(along * along - brush->k * far, 0));
        t = along + root > 0 ? far / (along + root) : 0;
    } else {
        t = along * brush->k;
    }
    if (!isfinite(t))
        t = 0;
    if (brush->spread == SVG_REPEAT)
        t -= floorf(t);
    else if (brush->spread == SVG_REFLECT)
        t = fabsf(t - 2 * floorf(t / 2 + 0.5f));
    int i = 0;
    while (i < brush->count && brush->offsets[i] <= t)
        i++;
    if (i == 0 || i == brush->count)
        return brush->colors[i ? i - 1 : 0];
    float from = brush->offsets[i - 1], to = brush->offsets[i];
    return svg_mix(brush->colors[i - 1], brush->colors[i],
                   (t - from) / (to - from));
}

/* Pixels. */

/* All four parts of a colour by by / 255, two at a time, rounded. */
static uint32_t svg_scaled(uint32_t color, uint32_t by) {
    uint32_t even = (color & 0xff00ff) * by + 0x800080;
    uint32_t odd = (color >> 8 & 0xff00ff) * by + 0x800080;
    even = (even + (even >> 8 & 0xff00ff)) >> 8 & 0xff00ff;
    odd = (odd + (odd >> 8 & 0xff00ff)) & 0xff00ff00;
    return even | odd;
}

/* Put color, from 0 to 1 of it, on a pixel. */
static void svg_blend(uint32_t *pixel, uint32_t color, float part) {
    uint32_t alpha = (uint32_t)((float)(color >> 24) * part + 0.5f);
    if (!alpha)
        return;
    color = svg_scaled(color | 0xff000000, alpha);
    *pixel = alpha == 255 ? color : color + svg_scaled(*pixel, 255 - alpha);
}

static int svg_by_top(const void *a, const void *b) {
    const struct svg_edge *x = a, *y = b;
    if (x->top == y->top)
        return (x->x > y->x) - (x->x < y->x);
    return (x->top > y->top) - (x->top < y->top);
}

/* Add from left to right on this row to cover, how much of each pixel, and to
 * steps, where whole ones start and stop. */
static void svg_span(float *cover, float *steps, float left, float right) {
    if (!(right > left))
        return;
    int first = (int)left, last = (int)right;
    if (first == last) {
        cover[first] += right - left;
        return;
    }
    cover[first] += (float)(first + 1) - left;
    cover[last] += right - (float)last;
    steps[first + 1] += 1;
    steps[last] -= 1;
}

/* Fill what the edges are around. Each row of pixels is looked at in SVG_ROWS
 * lines: which edges cross it, from left to right, and so what is inside. The
 * edges that cross are kept at the start of the list, in that order. */
static void svg_fill(struct svg *svg, const struct svg_brush *brush,
                     bool evenodd) {
    struct svg_edge *edges = svg->edges;
    int count = svg->edge_count, next = 0, active = 0, w = svg->w;
    float bottom = 0, left = (float)w, right = 0;

    if (!count || !svg_spend(svg, (int64_t)count * 20))
        return;
    qsort(edges, (size_t)count, sizeof *edges, svg_by_top);
    for (int i = 0; i < count; i++) {
        float end =
            edges[i].x + edges[i].slope * (edges[i].bottom - edges[i].top);
        bottom = fmaxf(bottom, edges[i].bottom);
        left = fminf(left, fminf(edges[i].x, end));
        right = fmaxf(right, fmaxf(edges[i].x, end));
    }
    int x0 = (int)fmaxf(left, 0), x1 = (int)fminf(ceilf(right), (float)w);
    int y0 = (int)edges[0].top;
    int y1 = (int)fminf(ceilf(bottom), (float)svg->h);
    if (x1 <= x0)
        return;
    struct svg_layer *layer = &svg->layers[svg->layer];
    layer->x0 = x0 < layer->x0 ? x0 : layer->x0;
    layer->y0 = y0 < layer->y0 ? y0 : layer->y0;
    layer->x1 = x1 > layer->x1 ? x1 : layer->x1;
    layer->y1 = y1 > layer->y1 ? y1 : layer->y1;
    const float line = 1.0f / SVG_ROWS;
    for (int y = y0; y < y1; y++) {
        bool any = false;
        for (int row = 0; row < SVG_ROWS; row++) {
            float at = (float)y + ((float)row + 0.5f) * line;
            int kept = 0;
            int64_t steps = active + 1;
            for (int i = 0; i < active; i++) {
                struct svg_edge e = edges[i];
                if (e.bottom <= at)
                    continue;
                e.now = e.x + e.slope * (at - e.top);
                int k = kept++;
                for (; k > 0 && edges[k - 1].now > e.now; k--, steps++)
                    edges[k] = edges[k - 1];
                edges[k] = e;
                /* Those of one line alone can take for ever. */
                if (steps > svg->work / 4) {
                    svg_fail(svg, svg_large);
                    return;
                }
            }
            active = kept;
            for (; next < count && edges[next].top <= at; next++, steps++) {
                struct svg_edge e = edges[next];
                if (e.bottom <= at)
                    continue;
                e.now = e.x + e.slope * (at - e.top);
                int k = active++;
                for (; k > 0 && edges[k - 1].now > e.now; k--, steps++)
                    edges[k] = edges[k - 1];
                edges[k] = e;
                /* Those of one line alone can take for ever. */
                if (steps > svg->work / 4) {
                    svg_fail(svg, svg_large);
                    return;
                }
            }
            if (!svg_spend(svg, 4 * (steps + active)))
                return;
            for (int i = 0, winding = 0; i + 1 < active; i++) {
                winding += edges[i].winding;
                if (evenodd ? winding & 1 : winding) {
                    float from = fmaxf(edges[i].now, (float)x0);
                    float to = fminf(edges[i + 1].now, (float)x1);
                    svg_span(svg->cover, svg->cover + w + 1, from, to);
                    any = true;
                }
            }
        }
        if (!any)
            continue;
        if (!svg_spend(svg, (int64_t)(x1 - x0) * (3 + brush->count)))
            return;
        uint32_t *pixels = layer->pixels + (size_t)y * (size_t)w;
        float whole = 0;
        for (int x = x0; x < x1; x++) {
            whole += svg->cover[w + 1 + x];
            float part = (whole + svg->cover[x]) * line;
            if (part > 0)
                svg_blend(&pixels[x],
                          brush->count ? svg_gradient_at(brush, x, y)
                                       : brush->color,
                          fminf(part, 1) * brush->alpha);
        }
        memset(svg->cover + x0, 0, (size_t)(x1 - x0 + 1) * sizeof(float));
        memset(svg->cover + w + 1 + x0, 0,
               (size_t)(x1 - x0 + 1) * sizeof(float));
    }
}

/* From a to b, in pixels. */
static void svg_edge(struct svg *svg, struct path_point a,
                     struct path_point b) {
    int winding = 1;

    if (a.y > b.y) {
        struct path_point t = a;
        a = b;
        b = t;
        winding = -1;
    }
    float slope = (b.x - a.x) / (b.y - a.y);
    /* This is false for a NaN too. */
    if (!(a.y < (float)svg->h && b.y > 0 && b.y > a.y) || !isfinite(slope) ||
        !isfinite(a.x))
        return;
    if (a.y < 0) {
        a.x -= a.y * slope;
        a.y = 0;
    }
    if (!svg_grow(svg, &svg->edges, svg->edge_count, &svg->edge_room,
                  sizeof *svg->edges, SVG_MOST_EDGES))
        return;
    svg->edges[svg->edge_count++] =
        (struct svg_edge){ a.x, slope, a.y, b.y, 0, winding };
}

/* The edges of the inside of the path: every part of it is closed. */
SMALL static void svg_inside(struct svg *svg, const struct svg_matrix *m) {
    const struct path_segment *all = svg->pen.segments;
    struct path_point start = { 0 }, last = { 0 };

    for (int i = 0; i < svg->pen.count; i++) {
        if (all[i].starts) {
            svg_edge(svg, last, start);
            start = svg_place(m, all[i].a.x, all[i].a.y);
            last = start;
        }
        struct path_point to = svg_place(m, all[i].b.x, all[i].b.y);
        svg_edge(svg, last, to);
        last = to;
    }
    svg_edge(svg, last, start);
}

/* Strokes. */

struct svg_line {
    const struct svg_matrix *matrix;
    float half; /* its width */
    const struct svg_style *style;
};

/* One piece of a stroke. They are all wound the same way, so that where two
 * overlap is still inside. */
SMALL static void svg_piece(struct svg *svg, const struct svg_matrix *m,
                            struct path_point *p, int count) {
    float area = 0;
    for (int i = 0; i < count; i++)
        p[i] = svg_place(m, p[i].x, p[i].y);
    for (int i = 1; i + 1 < count; i++)
        area += (p[i].x - p[0].x) * (p[i + 1].y - p[0].y) -
                (p[i + 1].x - p[0].x) * (p[i].y - p[0].y);
    for (int i = 0; i < count; i++) {
        struct path_point a = p[i], b = p[(i + 1) % count];
        if (area < 0)
            svg_edge(svg, b, a);
        else
            svg_edge(svg, a, b);
    }
}

/* A slice of a circle round at, from the direction n, turning by angle. */
SMALL static void svg_slice(struct svg *svg, const struct svg_line *line,
                            struct path_point at, struct path_point n,
                            float angle) {
    struct path_point p[66];
    float bend = 4 * line->half * angle * angle;
    int steps = (int)fminf(ceilf(sqrtf(bend)), 64);

    p[0] = at;
    steps = steps < 1 ? 1 : steps;
    for (int i = 0; i <= steps; i++) {
        float turn = angle * (float)i / (float)steps;
        float c = cosf(turn) * line->half, s = sinf(turn) * line->half;
        p[i + 1] = (struct path_point){ at.x + n.x * c - n.y * s,
                                        at.y + n.x * s + n.y * c };
    }
    svg_piece(svg, line->matrix, p, steps + 2);
}

/* Where two lines meet, with the directions a and b, both of length 1. */
SMALL static void svg_join(struct svg *svg, const struct svg_line *line,
                           struct path_point at, struct path_point a,
                           struct path_point b) {
    float cross = a.x * b.y - a.y * b.x, dot = a.x * b.x + a.y * b.y;
    float side = cross > 0 ? line->half : -line->half,
          limit = line->style->miter;

    if (fabsf(cross) < 1e-4f && dot > 0)
        return;
    if (line->style->join == SVG_ROUND) {
        float to = side > 0 ? 1 : -1;
        svg_slice(svg, line, at, (struct path_point){ a.y * to, -a.x * to },
                  atan2f(cross, dot));
        return;
    }
    struct path_point p[4] = {
        at,
        { at.x + a.y * side, at.y - a.x * side },
        { at.x + b.y * side, at.y - b.x * side },
        at,
    };
    int count = 3;
    if (line->style->join == SVG_MITER && dot > -0.9999f &&
        2 / (1 + dot) <= limit * limit) {
        float far = side / (1 + dot);
        p[3] = p[2];
        p[2] = (struct path_point){ at.x + (a.y + b.y) * far,
                                    at.y - (a.x + b.x) * far };
        count = 4;
    }
    svg_piece(svg, line->matrix, p, count);
}

/* The end of a line that goes in direction d. */
SMALL static void svg_cap(struct svg *svg, const struct svg_line *line,
                          struct path_point at, struct path_point d) {
    float x = d.x * line->half, y = d.y * line->half;

    if (line->style->cap == SVG_ROUND_CAP) {
        svg_slice(svg, line, at, (struct path_point){ d.y, -d.x }, 3.14159265f);
    } else if (line->style->cap == SVG_SQUARE) {
        struct path_point p[4] = { { at.x + y, at.y - x },
                                   { at.x + y + x, at.y - x + y },
                                   { at.x - y + x, at.y + x + y },
                                   { at.x - y, at.y + x } };
        svg_piece(svg, line->matrix, p, 4);
    }
}

SMALL static void svg_outline(struct svg *svg, const struct svg_line *line) {
    const struct path_segment *all = svg->pen.segments;
    int count = svg->pen.count;

    for (int i = 0; i < count && !svg->wrong;) {
        struct path_point first = { 0 }, last = { 0 }, start = all[i].a, end;
        bool any = false, closed;
        do {
            struct path_point a = all[i].a, b = all[i].b;
            float dx = b.x - a.x, dy = b.y - a.y, length = hypotf(dx, dy);
            end = b;
            closed = all[i].closes;
            if (!(length > 0) || !isfinite(length))
                continue;
            struct path_point d = { dx / length, dy / length };
            float x = d.x * line->half, y = d.y * line->half;
            struct path_point p[4] = { { a.x + y, a.y - x },
                                       { b.x + y, b.y - x },
                                       { b.x - y, b.y + x },
                                       { a.x - y, a.y + x } };
            svg_piece(svg, line->matrix, p, 4);
            if (any)
                svg_join(svg, line, a, last, d);
            else
                first = d;
            any = true;
            last = d;
        } while (++i < count && !all[i].starts);
        if (any && closed) {
            svg_join(svg, line, start, last, first);
        } else {
            if (!any) /* a dot */
                first = last = (struct path_point){ 1, 0 };
            svg_cap(svg, line, end, last);
            svg_cap(svg, line, start,
                    (struct path_point){ -first.x, -first.y });
        }
    }
}

/* Shapes. */

/* The lines of a shape, by pen->scale larger than its numbers. */
SMALL static void svg_shape(struct svg *svg, int element) {
    struct path_pen *pen = &svg->pen;
    float w = svg->width, h = svg->height, d = svg_diagonal(svg);
#define SVG_GET(name, whole) svg_length(svg_get(svg, element, name), whole, 0)
#define SVG_AT(x, y)                                                           \
    (struct path_point) {                                                      \
        x, y                                                                   \
    }

    switch (svg->elements[element].kind) {
    case SVG_PATH: {
        const char *path = svg_get(svg, element, "d");
        if (path)
            path_follow(pen, path);
        break;
    }
    case SVG_POLYLINE:
    case SVG_POLYGON: {
        const struct svg_element *e = &svg->elements[element];
        for (int i = e->first; i < e->first + e->count; i++) {
            const char *p = svg->attributes[i].value;
            struct path_point at, start = { 0 };
            if (strcmp(svg->attributes[i].name, "points"))
                continue;
            for (int n = 0; path_number(&p, &at.x) && path_number(&p, &at.y);
                 n++) {
                if (n)
                    path_line(pen, at);
                else
                    path_move(pen, start = at);
            }
            if (e->kind == SVG_POLYGON && pen->count)
                path_close(pen, start);
        }
        break;
    }
    case SVG_LINE:
        path_move(pen, SVG_AT(SVG_GET("x1", w), SVG_GET("y1", h)));
        path_line(pen, SVG_AT(SVG_GET("x2", w), SVG_GET("y2", h)));
        break;
    case SVG_RECT: {
        float x = SVG_GET("x", w), y = SVG_GET("y", h);
        float wide = SVG_GET("width", w), high = SVG_GET("height", h);
        float rx = svg_length(svg_get(svg, element, "rx"), w, -1);
        float ry = svg_length(svg_get(svg, element, "ry"), h, -1);
        if (!(wide > 0) || !(high > 0))
            return;
        rx = rx < 0 ? fmaxf(ry, 0) : rx;
        ry = ry < 0 ? rx : ry;
        rx = fminf(rx, wide / 2);
        ry = fminf(ry, high / 2);
        bool round = rx > 0 && ry > 0;
        if (!round)
            rx = ry = 0;
        path_move(pen, SVG_AT(x + rx, y));
        path_line(pen, SVG_AT(x + wide - rx, y));
        if (round)
            path_arc(pen, rx, ry, 0, false, true, SVG_AT(x + wide, y + ry));
        path_line(pen, SVG_AT(x + wide, y + high - ry));
        if (round)
            path_arc(pen, rx, ry, 0, false, true,
                     SVG_AT(x + wide - rx, y + high));
        path_line(pen, SVG_AT(x + rx, y + high));
        if (round)
            path_arc(pen, rx, ry, 0, false, true, SVG_AT(x, y + high - ry));
        path_line(pen, SVG_AT(x, y + ry));
        if (round)
            path_arc(pen, rx, ry, 0, false, true, SVG_AT(x + rx, y));
        path_close(pen, SVG_AT(x + rx, y));
        break;
    }
    default: {
        float x = SVG_GET("cx", w), y = SVG_GET("cy", h);
        float rx = SVG_GET("r", d), ry = rx;
        if (svg->elements[element].kind == SVG_ELLIPSE) {
            rx = svg_length(svg_get(svg, element, "rx"), w, -1);
            ry = svg_length(svg_get(svg, element, "ry"), h, -1);
            rx = rx < 0 ? ry : rx;
            ry = ry < 0 ? rx : ry;
        }
        if (!(rx > 0) || !(ry > 0))
            return;
        path_move(pen, SVG_AT(x + rx, y));
        path_arc(pen, rx, ry, 0, false, true, SVG_AT(x - rx, y));
        path_arc(pen, rx, ry, 0, false, true, SVG_AT(x + rx, y));
        path_close(pen, SVG_AT(x + rx, y));
    }
    }
#undef SVG_GET
#undef SVG_AT
}

SMALL static void svg_draw_shape(struct svg *svg, int element,
                                 const struct svg_style *s, float opacity) {
    struct svg_matrix m = s->matrix;
    /* At most this many pixels for each of its numbers. */
    float scale = hypotf(hypotf(m.a, m.b), hypotf(m.c, m.d));
    float box[4] = { INFINITY, INFINITY, -INFINITY, -INFINITY };

    if (!(scale > 0) || !isfinite(scale) || !isfinite(1 / scale))
        return;
    m = (struct svg_matrix){ m.a / scale, m.b / scale, m.c / scale,
                             m.d / scale, m.e,         m.f };
    svg->pen.count = 0;
    svg->pen.drawing = false;
    svg->pen.at = (struct path_point){ 0 };
    svg->pen.scale = scale;
    svg->pen.most = SVG_MOST_LINES;
    svg_shape(svg, element);
    if (svg->pen.count > SVG_MOST_LINES / 2) {
        svg_fail(svg, svg_large);
        return;
    }
    if (!svg_spend(svg, svg->pen.count))
        return;
    for (int i = 0; i < svg->pen.count; i++) {
        const struct path_segment *line = &svg->pen.segments[i];
        box[0] = fminf(box[0], fminf(line->a.x, line->b.x) / scale);
        box[1] = fminf(box[1], fminf(line->a.y, line->b.y) / scale);
        box[2] = fmaxf(box[2], fmaxf(line->a.x, line->b.x) / scale);
        box[3] = fmaxf(box[3], fmaxf(line->a.y, line->b.y) / scale);
    }
    for (int stroke = 0; stroke < 2; stroke++) {
        const struct svg_paint *paint = stroke ? &s->stroke : &s->fill;
        struct svg_brush brush = {
            .color = paint->kind == SVG_CURRENT ? s->color : paint->color,
            .alpha = opacity * (stroke ? s->stroke_opacity : s->fill_opacity),
        };
        if (paint->kind == SVG_NONE || !(brush.alpha > 0) ||
            (stroke && !(s->width > 0)) ||
            (paint->kind == SVG_GRADIENT &&
             !svg_gradient(svg, paint->gradient, s, box, &brush)))
            continue;
        svg->edge_count = 0;
        if (stroke)
            svg_outline(svg, &(struct svg_line){ &m, s->width * scale / 2, s });
        else
            svg_inside(svg, &m);
        svg_fill(svg, &brush, !stroke && s->evenodd);
    }
}

/* Draw on a layer of its own until svg_pop, which puts it on the one below. */
SMALL static bool svg_push(struct svg *svg) {
    size_t bytes = (size_t)svg->w * (size_t)svg->h * sizeof(uint32_t);
    struct svg_layer *layer = &svg->layers[svg->layer + 1];

    if ((size_t)(svg->layer + 1) > SVG_MOST_LAYERS / bytes)
        return svg_fail(svg, svg_large);
    if (!layer->pixels && !(layer->pixels = calloc(1, bytes)))
        return svg_fail(svg, svg_memory);
    layer->x0 = svg->w;
    layer->y0 = svg->h;
    layer->x1 = layer->y1 = 0;
    svg->layer++;
    return true;
}

static void svg_pop(struct svg *svg, float opacity) {
    struct svg_layer top = svg->layers[svg->layer--];
    struct svg_layer *under = &svg->layers[svg->layer];
    uint32_t part = (uint32_t)(opacity * 255 + 0.5f);

    if (top.x1 <= top.x0 || top.y1 <= top.y0 ||
        !svg_spend(svg, 5 * (int64_t)(top.x1 - top.x0) * (top.y1 - top.y0)))
        return;
    under->x0 = top.x0 < under->x0 ? top.x0 : under->x0;
    under->y0 = top.y0 < under->y0 ? top.y0 : under->y0;
    under->x1 = top.x1 > under->x1 ? top.x1 : under->x1;
    under->y1 = top.y1 > under->y1 ? top.y1 : under->y1;
    for (int y = top.y0; y < top.y1; y++) {
        size_t row = (size_t)y * (size_t)svg->w;
        for (int x = top.x0; x < top.x1; x++) {
            uint32_t *pixel = &top.pixels[row + (size_t)x];
            uint32_t color = svg_scaled(*pixel, part);
            uint32_t *to = &under->pixels[row + (size_t)x];
            if (color)
                *to = color + svg_scaled(*to, 255 - (color >> 24));
            *pixel = 0;
        }
    }
}

/* Draw an element and all in it. It calls itself at most SVG_MOST_DEPTH deep,
 * as svg_parse refuses more. */
SMALL static void svg_draw(struct svg *svg, int element,
                           const struct svg_style *parent) {
    const struct svg_element *e = &svg->elements[element];
    struct svg_style s = *parent;
    struct svg_own own = { .opacity = 1 };

    if (e->kind == SVG_OTHER || e->kind == SVG_LINEAR ||
        e->kind == SVG_RADIAL || e->kind == SVG_STOP ||
        !svg_spend(svg, (int64_t)e->count * 100 + 10))
        return;
    for (int i = e->first; i < e->first + e->count; i++)
        svg_property(svg, &s, &own, svg->attributes[i].name,
                     svg->attributes[i].value);
    if (own.none || !(own.opacity > 0))
        return;
    if (e->kind >= SVG_UNDRAWN || (e->kind == SVG_ROOT && element)) {
        if (!s.hidden)
            svg->lacks |= 1u << (e->kind == SVG_ROOT ? SVG_NESTED
                                                     : e->kind - SVG_UNDRAWN);
        return;
    }
    bool group = e->kind <= SVG_SWITCH;
    if (!group && s.hidden)
        return;
    if (!group && !s.stroke.kind)
        own.lacks &= ~(1u << SVG_DASHES | 1u << SVG_ORDER | 1u << SVG_EFFECT);
    svg->lacks |= own.lacks;
    if (own.transform)
        s.matrix = svg_transform(svg, s.matrix, own.transform);
    /* What overlaps in it must not show through, so it is drawn on its own
     * first. Not needed for one colour. */
    bool apart = own.opacity < 1 && (group || (s.fill.kind && s.stroke.kind));
    if (apart && !svg_push(svg))
        return;
    if (group) {
        for (int i = element + 1; i < e->end && !svg->wrong;
             i = svg->elements[i].end) {
            if (e->kind == SVG_SWITCH && svg->elements[i].kind >= SVG_UNDRAWN)
                continue;
            svg_draw(svg, i, &s);
            if (e->kind == SVG_SWITCH && svg->elements[i].kind)
                break;
        }
    } else {
        /* Animations are inside what they move. */
        for (int i = element + 1; i < e->end; i = svg->elements[i].end)
            if (svg->elements[i].kind >= SVG_UNDRAWN)
                svg->lacks |= 1u << (svg->elements[i].kind - SVG_UNDRAWN);
        svg_draw_shape(svg, element, &s, apart ? 1 : own.opacity);
    }
    if (apart)
        svg_pop(svg, own.opacity);
}

SMALL static void svg_free(struct svg *svg) {
    free(svg->text);
    free(svg->elements);
    free(svg->attributes);
    free(svg->ids);
    free(svg->pen.segments);
    free(svg->edges);
    free(svg->cover);
    for (int i = 1; i < SVG_MOST_DEPTH + 2; i++)
        free(svg->layers[i].pixels);
}

SMALL bool sw__svg_is(const unsigned char *bytes, size_t size) {
    size_t i = size >= 3 && !memcmp(bytes, "\xef\xbb\xbf", 3) ? 3 : 0;
    while (i < size && svg_space((char)bytes[i]))
        i++;
    return i < size && bytes[i] == '<';
}

SMALL const char *sw__svg_size(const unsigned char *bytes, size_t size,
                               float *width, float *height) {
    struct svg svg = { 0 };
    if (svg_parse(&svg, bytes, size, true))
        svg_measure(&svg, width, height);
    svg_free(&svg);
    return svg.wrong;
}

SMALL const char *sw__svg_draw(const unsigned char *bytes, size_t size,
                               struct picture_part part, uint32_t *pixels,
                               int w, int h, unsigned *lacks) {
    struct svg svg = {
        .layers = { { .pixels = pixels } },
        .w = w,
        .h = h,
        .work = SVG_MOST_WORK,
    };
    size_t count = (size_t)w * (size_t)h;
    float width, height;

    memset(pixels, 0, count * sizeof *pixels);
    svg.cover = calloc((size_t)w + 1, 2 * sizeof *svg.cover);
    if (!svg.cover)
        svg_fail(&svg, svg_memory);
    else if (svg_parse(&svg, bytes, size, false) && svg_list_ids(&svg) &&
             svg_measure(&svg, &width, &height)) {
        float x = (float)w / part.w, y = (float)h / part.h;
        struct svg_style s = {
            .matrix = svg_times(
                (struct svg_matrix){ x, 0, 0, y, -part.x * x, -part.y * y },
                svg.view),
            .fill = { .kind = SVG_PLAIN, .color = 0xff000000 },
            .fill_opacity = 1,
            .stroke_opacity = 1,
            .width = 1,
            .miter = 4,
            .color = 0xff000000,
        };
        svg_draw(&svg, 0, &s);
    }
    *lacks = svg.lacks;
    svg_free(&svg);
    /* From colours multiplied by their alpha to straight ones. */
    for (size_t i = 0; i < count && !svg.wrong; i++) {
        uint32_t c = pixels[i], a = c >> 24;
        if (!a || a == 255)
            continue;
        pixels[i] = a << 24;
        for (int shift = 0; shift < 24; shift += 8) {
            uint32_t v = ((c >> shift & 255) * 255 + a / 2) / a;
            pixels[i] |= (v > 255 ? 255 : v) << shift;
        }
    }
    return svg.wrong;
}
