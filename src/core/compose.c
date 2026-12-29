/* libxkbcommon has the sequences, in a table of about 80 KB. Most people never
 * type one, so it is only loaded for a key that can start one. */
#define _GNU_SOURCE
#include "compose.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* As setlocale would choose, but without changing the app's locale. */
static const char *locale(void) {
    static const char *const names[] = { "LC_ALL", "LC_CTYPE", "LANG" };
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        const char *value = getenv(names[i]);
        if (value && *value)
            return value;
    }
    return "C";
}

static bool in_folder(const char *variable, const char *file) {
    char path[4096];
    const char *folder = getenv(variable);
    if (!folder || !*folder)
        return false;
    int n = snprintf(path, sizeof path, "%s/%s", folder, file);
    return n < (int)sizeof path && access(path, R_OK) == 0;
}

/* A table of the user's own can start a sequence with any key. So does the one
 * for Amharic, with a backslash. */
static bool any_key(void) {
    const char *file = getenv("XCOMPOSEFILE");
    return (file && *file) || in_folder("XDG_CONFIG_HOME", "XCompose") ||
           in_folder("HOME", ".config/XCompose") ||
           in_folder("HOME", ".XCompose") || !strncmp(locale(), "am_", 3);
}

/* The keys that start a sequence in the other tables of libX11. */
static bool starts(xkb_keysym_t sym) {
    return sym == XKB_KEY_Multi_key ||
           /* To dead_longsolidusoverlay, which libxkbcommon 1.6 has no name
            * for. */
           (sym >= XKB_KEY_dead_grave && sym <= 0xfe93) ||
           /* One key for two letters: Breton, Khmer and Arabic. */
           (sym >= XKB_KEY_ch && sym <= XKB_KEY_C_H) ||
           (sym >= 0x10017fb && sym <= 0x10017ff) ||
           (sym >= 0x100fef5 && sym <= 0x100fefb);
}

static void load(struct compose *c) {
    struct xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if (!context)
        return;
    struct xkb_compose_table *table = xkb_compose_table_new_from_locale(
        context, locale(), XKB_COMPOSE_COMPILE_NO_FLAGS);
    if (!table) /* an unknown locale: use the common sequences */
        table = xkb_compose_table_new_from_locale(context, "C",
                                                  XKB_COMPOSE_COMPILE_NO_FLAGS);
    if (table)
        c->state = xkb_compose_state_new(table, XKB_COMPOSE_STATE_NO_FLAGS);
    xkb_compose_table_unref(table);
    xkb_context_unref(context);
}

enum compose_does compose_key(struct compose *c, uint64_t field,
                              xkb_keysym_t sym, char *text, size_t size) {
    if (!c->state && !c->tried) {
        if (!c->looked)
            c->any_key = any_key();
        c->looked = true;
        if (c->any_key || starts(sym)) {
            c->tried = true;
            load(c);
        }
    }
    if (!c->state)
        return COMPOSE_PASS;
    if (field != c->field)
        compose_reset(c);
    c->field = field;
    for (;;) {
        /* Shift and such don't count. */
        if (xkb_compose_state_feed(c->state, sym) == XKB_COMPOSE_FEED_IGNORED)
            return COMPOSE_PASS;
        switch (xkb_compose_state_get_status(c->state)) {
        case XKB_COMPOSE_COMPOSING:
            return COMPOSE_SWALLOW;
        case XKB_COMPOSE_COMPOSED:
            xkb_compose_state_get_utf8(c->state, text, size);
            compose_reset(c);
            return COMPOSE_TYPE;
        case XKB_COMPOSE_CANCELLED:
            compose_reset(c);
            if (sym == XKB_KEY_Escape || sym == XKB_KEY_BackSpace)
                return COMPOSE_SWALLOW;
            /* There is no such letter, so drop the accent and take
             * this key as the first one. That can't cancel. */
            break;
        default:
            return COMPOSE_PASS;
        }
    }
}

void compose_reset(struct compose *c) {
    if (c->state)
        xkb_compose_state_reset(c->state);
}

void compose_free(struct compose *c) {
    xkb_compose_state_unref(c->state);
    *c = (struct compose){ 0 };
}
