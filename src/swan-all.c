/* All of swan as one file to the compiler, which makes the library that apps
 * get, lib/swan.o. Compiled together with -fwhole-program, apps are 13 to 20 KB
 * smaller than with a library of separate files: GCC sees every call, and drops
 * or inlines what only swan uses. swan-public.h marks what has to stay, made
 * from the public headers. For working on swan, make compiles each file by
 * itself. make check tests that none is missing here. */
#define _GNU_SOURCE
#include "swan-public.h"

/* Made by wayland-scanner and tools/embed-font.py. */
#include "cursor-shape-v1-protocol.c"
#include "ext-workspace-v1-protocol.c"
#include "font-default.c"
#include "fractional-scale-v1-protocol.c"
#include "tablet-unstable-v2-protocol.c"
#include "viewporter-protocol.c"
#include "wlr-foreign-toplevel-management-unstable-v1-protocol.c"
#include "wlr-layer-shell-unstable-v1-protocol.c"
#include "xdg-decoration-unstable-v1-protocol.c"
#include "xdg-shell-protocol.c"

#include "core/canvas.c"
#include "core/channel-io.c"
#include "core/channel.c"
#include "core/clipboard.c"
#include "core/compose.c"
#include "core/desktop.c"
#include "core/dock.c"
#include "core/edit.c"
#include "core/img.c"
#include "core/io.c"
#include "core/keep.c"
#include "core/layout.c"
#include "core/palette.c"
#include "core/path.c"
#include "core/picture.c"
#include "core/shot-controls.c"
#include "core/shot.c"
#include "core/surface.c"
#include "core/svg.c"
#include "core/swan.c"
#include "core/system-theme.c"
#include "core/task-thread.c"
#include "core/task.c"
#include "core/themes.c"
#include "core/tiny-font.c"
#include "core/ui.c"
#include "core/work.c"

#include "components/alert.c"
#include "components/badge.c"
#include "components/btn.c"
#include "components/checkbox.c"
#include "components/collapse.c"
#include "components/divider.c"
#include "components/graph.c"
#include "components/icon.c"
#include "components/pad.c"
#include "components/progress.c"
#include "components/radial-progress.c"
#include "components/radio.c"
#include "components/range.c"
#include "components/stat.c"
#include "components/stepper.c"
#include "components/tabs.c"
#include "components/toggle.c"
#include "components/waveform.c"

#include "system/battery.c"
#include "system/brightness.c"
#include "system/cores.c"
#include "system/cpu-temperature.c"
#include "system/cpu.c"
#include "system/disk-io.c"
#include "system/disk.c"
#include "system/free.c"
#include "system/host.c"
#include "system/interface.c"
#include "system/memory.c"
#include "system/network.c"
#include "system/processes.c"
#include "system/pss.c"
#include "system/set-brightness.c"
#include "system/temperature.c"
#include "system/uptime.c"
#include "system/volume.c"
#include "system/wifi.c"

/* Vendored code, so its warnings aren't ours to fix. Each file asks for a
 * standard, which the first header has settled already. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wpointer-arith"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-function"
#undef _DEFAULT_SOURCE
#undef _POSIX_C_SOURCE
#include "../third_party/liburing/setup.c"

#include "../third_party/liburing/queue.c"

#undef _POSIX_C_SOURCE
#include "../third_party/liburing/register.c"
#pragma GCC diagnostic pop
