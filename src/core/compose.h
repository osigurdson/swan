/* Internal: letters typed with several keys, such as a dead acute and e for é,
 * or the Compose key. No Wayland here, so tests can type without a window. */
#ifndef SWAN_COMPOSE_H
#define SWAN_COMPOSE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <xkbcommon/xkbcommon-compose.h>

struct compose {
    struct xkb_compose_state *state; /* NULL until a key needs it */
    bool tried;                      /* to load it */
    bool looked, any_key; /* any key may start a sequence, not only a few */
    uint64_t field;       /* where the last key went */
};

enum compose_does {
    COMPOSE_PASS,    /* nothing: the key means what it always does */
    COMPOSE_SWALLOW, /* it is part of a sequence, or only ended one */
    COMPOSE_TYPE,    /* it finished one: type text */
};

/* A key was pressed in a field. Not for repeats, or with Ctrl or Alt. */
enum compose_does compose_key(struct compose *c, uint64_t field,
                              xkb_keysym_t sym, char *text, size_t size);
/* Forget the keys so far. */
void compose_reset(struct compose *c);
void compose_free(struct compose *c);

#endif
