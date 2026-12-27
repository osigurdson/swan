# liburing in swan

The part of [liburing](https://github.com/axboe/liburing) 2.15 (commit `d41bf92`) that `src/core/io.c`
uses, under its MIT licence. swan compiles it in, so apps don't need the system's liburing.

Changes from upstream:

- `lib.h` and `syscall.h` always use the libc syscall wrappers in `arch/generic`. The inline
  assembly for each architecture is left out.
- `syscall.h` includes `"liburing.h"` with quotes, so `tools/amalgamate.py` inlines it.
- `include/liburing/compat.h` is written by hand. Upstream's `configure` generates it.

To update, copy the same files from a newer release and make these changes again.
