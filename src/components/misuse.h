#ifndef SWAN_MISUSE_H
#define SWAN_MISUSE_H

#include <stdio.h>
#include <stdlib.h>

/* Say what was wrong with a call to a component, and stop. */
static inline void component_misuse(const char *message) {
    fprintf(stderr, "swan: %s\n", message);
    abort();
}

#endif
