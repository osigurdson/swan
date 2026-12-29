/* Letters typed with several keys: what each key does, without a window. */
#define _GNU_SOURCE
#include "compose.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static char text[256];

/* The text a key made, "swallow", or "pass". */
static const char *press(struct compose *c, uint64_t field, xkb_keysym_t sym) {
    switch (compose_key(c, field, sym, text, sizeof text)) {
    case COMPOSE_TYPE:
        return text;
    case COMPOSE_SWALLOW:
        return "swallow";
    case COMPOSE_PASS:
        break;
    }
    return "pass";
}

#define KEY(sym, want) assert(!strcmp(press(&c, 1, XKB_KEY_##sym), want))

static void sequences(void) {
    struct compose c = { 0 };

    KEY(dead_acute, "swallow");
    KEY(e, "é");
    KEY(e, "pass");
    KEY(dead_caron, "swallow");
    KEY(Shift_L, "pass"); /* and the sequence goes on */
    KEY(d, "ď");
    KEY(dead_acute, "swallow");
    KEY(space, "'");
    KEY(Multi_key, "swallow");
    KEY(quotedbl, "swallow");
    KEY(a, "ä");

    /* No such letter: the last key counts, and can start another. */
    KEY(dead_acute, "swallow");
    KEY(x, "pass");
    KEY(e, "pass");
    KEY(dead_acute, "swallow");
    KEY(dead_caron, "swallow");
    KEY(d, "ď");
    KEY(dead_acute, "swallow");
    KEY(Return, "pass");

    /* These only cancel it. */
    KEY(dead_acute, "swallow");
    KEY(Escape, "swallow");
    KEY(Escape, "pass");
    KEY(dead_acute, "swallow");
    KEY(BackSpace, "swallow");
    KEY(BackSpace, "pass");

    /* A click, or another field. */
    KEY(dead_acute, "swallow");
    compose_reset(&c);
    KEY(e, "pass");
    KEY(dead_acute, "swallow");
    assert(!strcmp(press(&c, 2, XKB_KEY_e), "pass"));

    compose_free(&c);
    assert(!c.state);
}

static void loading(const char *own) {
    struct compose c = { 0 };

    /* Only a key that may start a sequence loads the table. */
    KEY(a, "pass");
    KEY(eacute, "pass");
    KEY(Escape, "pass");
    compose_reset(&c);
    assert(!c.state && !c.tried);
    KEY(dead_acute, "swallow");
    assert(c.state);
    compose_free(&c);

    /* An Arabic key for two letters. */
    assert(!strcmp(press(&c, 1, 0x100fefb), "لا"));
    compose_free(&c);

    /* In Amharic a backslash can. */
    setenv("LC_ALL", "am_ET.UTF-8", 1);
    KEY(backslash, "swallow");
    KEY(minus, "|");
    compose_free(&c);

    /* An empty variable doesn't count. An unknown locale has the usual ones. */
    setenv("LC_ALL", "", 1);
    setenv("LC_CTYPE", "", 1);
    setenv("LANG", "xx_XX.UTF-8", 1);
    KEY(dead_acute, "swallow");
    KEY(e, "é");
    compose_free(&c);
    setenv("LC_ALL", "C", 1);

    /* The user's own can start with any key. */
    setenv("XCOMPOSEFILE", own, 1);
    KEY(a, "swallow");
    KEY(b, "a longer text");
    KEY(dead_acute, "pass"); /* not in there */
    compose_free(&c);

    /* Without a table, keys pass, and it isn't tried again. */
    unsetenv("XCOMPOSEFILE");
    setenv("XLOCALEDIR", "/nonexistent", 1);
    KEY(dead_acute, "pass");
    assert(c.tried && !c.state);
    unsetenv("XLOCALEDIR");
    KEY(dead_acute, "pass");
    compose_free(&c);
}

int main(void) {
    char dir[] = "/tmp/swan-compose-test-XXXXXX", own[64];

    /* Not the desktop's own table or locale. */
    assert(mkdtemp(dir));
    setenv("HOME", dir, 1);
    setenv("LC_ALL", "C", 1);
    setenv("XKB_LOG_LEVEL", "critical", 1); /* some are meant to fail */
    unsetenv("XDG_CONFIG_HOME");
    unsetenv("XCOMPOSEFILE");
    snprintf(own, sizeof own, "%s/XCompose", dir);
    FILE *f = fopen(own, "w");
    assert(f && fputs("<a> <b> : \"a longer text\"\n", f) >= 0 &&
           fclose(f) == 0);

    sequences();
    loading(own);
    unlink(own);
    rmdir(dir);
    puts("compose-test: ok");
    return 0;
}
