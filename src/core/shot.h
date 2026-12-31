/* Internal: what shot.c and explore.c share, for swan agent. */
#ifndef SWAN_SHOT_H
#define SWAN_SHOT_H

#include "io.h"
#include "ui.h"

/* What uses the app before the picture is taken. */
struct actor {
    sw_ui *ui;
    struct io_loop *loop;
    int ticks;
    uint32_t *pixels;
    int width, height; /* of pixels */
    uint32_t ms;
    int turns; /* of the loop that waits may still take, or 0 for any */
};

/* One line of SWAN_SHOT_INPUT, which it changes. name is how to call it in a
 * message. False if it can't be done, or an app's rule is broken by it. */
bool shot_line(struct actor *a, const char *name, char *line);
/* What app.rules says is wrong now, or NULL. */
const char *shot_broken(const struct actor *a);

/* Try what a user could do, in every order, for so many seconds. False if
 * something went wrong. texts is what to type, and skip what not to click: a
 * line for each. */
bool shot_explore(struct actor *a, double seconds, const char *texts,
                  const char *skip);
/* The names of the shortcuts that the app has asked for (shot-controls.c). */
int shot_shortcuts(const char *const **names);

#endif
