/* What only the host of swan run --watch calls, cli/templates/hot-host.c. Apps
 * don't include this: it isn't beside swan.h in an installed swan, and can
 * change in any version. Every library has these, and an app leaves them out.
 */
#ifndef SWAN_HOST_H
#define SWAN_HOST_H

#include "swan.h"

/* Drop what the app's code owns on the GPU, before the watch host unloads it.
 */
void sw_release_surfaces(sw_ui *ui);
/* Draw the window contents behind a non-interactive overlay. Call first in
 * draw. Input is blocked for this frame. Subsequent sw_fill and sw_text
 * calls use window coordinates, even if draw ended with sw_space. */
void sw_backdrop(sw_ui *ui, void (*draw)(sw_ui *, void *), void *state);

/* Events with their own state, all cancelled by sw_io_close. call must run
 * run(arg), and can do it on another thread as long as it waits for it to
 * finish. */
sw_io *sw_io_open(sw_io *parent, void *state,
                  void (*call)(void *data, void (*run)(void *arg), void *arg),
                  void *data);
void sw_io_close(sw_io *io);
/* Draw a hot module with its own event scope, then restore the host's. */
sw_io *sw_io_bind(sw_ui *ui, sw_io *io);

#endif
