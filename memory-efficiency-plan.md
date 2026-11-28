# Swan buffer memory efficiency

Try reclaiming Swan’s spare Wayland buffer after the window has stopped redrawing.
Keep the buffer reuse that makes bursts of updates cheap, and measure how the
first redraw after idle feels.

## Current behavior

Swan paints directly into a shared-memory buffer and submits it to the compositor.
It starts with one buffer and can allocate a second if the first is still busy.
When both are busy, Swan keeps a redraw pending and paints the latest state once
a buffer is available. A buffer is safe to write into again after
`wl_buffer.release`. Released buffers currently stay mapped for reuse.
[Buffer selection and redraw](src/swan.c#L425)

Each buffer uses four bytes per physical pixel. At 3840 × 2160, reclaiming one
buffer drops 31.6 MiB of mapped pixel storage from Swan. At 540 × 192, the same
change drops about 0.4 MiB. A window that has only needed one buffer has no spare
to reclaim.

## First experiment

1. Start with an internal **1 second idle timeout** measured from the last
   successful frame commit. A poll that leaves the window clean leaves the
   deadline alone.
2. During active drawing, prefer a released buffer with the current dimensions
   before allocating into an empty slot. This also handles the case where
   trimming leaves the reusable buffer in the second slot.
3. When the window has no redraw pending and the deadline has passed, retain
   at most one current-size buffer if releases permit. Destroy only released
   buffers. If both current-size buffers are released, keep the most recently
   used one. If one is still with the compositor, reclaim the released spare
   and allocate a replacement on the next redraw if needed.
4. Reclaim released buffers at obsolete sizes after a resize or scale change.
   If a buffer is still busy, reconsider it when its release arrives. Fold the
   idle deadline into the existing event-loop timeout and wake for it only when
   there is a buffer eligible for reclamation.

## How to try it

- Add create, release, and trim messages under `SWAN_DEBUG` with the slot and
  buffer size. Confirm through the trace that the spare is released before it
  is destroyed and that a quiet window settles to one current-size buffer.
- Compare the existing and experimental builds with `./cpu` and a window
  maximized on a 4K output. Exercise idle, a burst of pointer-driven redraws,
  the first interaction after idle, and live resize. Include a quiet period
  after shrinking the window to check that obsolete large buffers are reclaimed.
- Record framebuffer allocations per burst, CPU time during the burst, and
  time from the first input after idle to frame commit. Try the interaction
  by hand as well, since commit timing excludes compositor presentation.
- Record framebuffer bytes mapped by Swan before and after trimming. If
  comparing desktop memory, include the compositor and account for shared
  pages once. Swan’s RSS alone cannot show the compositor’s retained image.
- Run `make test` and `make check`, and verify with a Wayland trace that a
  pending redraw resumes after a release when both buffers are busy.

Keep the policy if it recovers meaningful memory on large windows without a
noticeable hitch after idle. Tune the timeout if pauses during ordinary use
cause repeated allocations.

## Small fixes noted

- `add_node` in `src/ui.c` calls `realloc` on the `nodes` array for every node,
  to keep it the same capacity as `layout`, even when the capacity hasn't
  changed. It's a no-op in practice, so it costs a library call per widget
  per frame, not memory. Only realloc `nodes` when `reserve` grew `layout`.

## Findings, 2026-11-27 (layout-themes branch)

- **Pixel buffers dominate memory.** Private memory of a swan app is about 300 KiB (node
  arrays, the 50 KB font cache, heap, stack); system monitors usually show only that. The
  window's buffers are shared memory (`RssShmem`), width x height x 4 bytes each, one or two.
  That's the floor for CPU drawing; GPU drawing would add tens of MB of driver.
- **Buffers are reused correctly**, only after the compositor's release, and the second one is
  only created when the first is still held. Resizing does recreate both at every size step
  (memfd, mmap, pool); grow-only buffers would make resizing cheaper, not smaller.
- **Frames**: motion only redraws when hover changes, frames wait for the frame callback, and
  there are at most 30 a second (`FRAME_MS` in `src/swan.c`).
- **Rounded fills were the hot spot**: a square root per pixel of every rounded shape. Now only
  the corner squares do it; a DAW frame went from 7 ms to 2 ms, pixel-identical.
- **What's left is full repaints.** A busy app (the DAW playing) redraws the whole window 30
  times a second even when only the playhead column, the meters and part of the waveform
  changed, and the compositor re-uploads all of it.

## Next: repaint regions

Repaint only what changed, and report only that to the compositor
(`wl_surface_damage_buffer` per rectangle instead of the whole buffer).

- **How**: hash what each region draws (its rectangle, colours, text, values, hover) and
  compare with the last frame. Unchanged: keep its pixels, which are still in the buffer if
  swan draws into the same buffer it last showed (or copies the damaged parts across from it,
  with two buffers). Changed or moved: repaint its old and new rectangles.
- **Which regions**: start automatic, at the card level (nodes with a background), which suits
  how apps are written (the DAW's track cards, the monitor's meters). Add an explicit
  `SWAN_REPAINT_BOUNDARY` style only if an app needs finer control. Missing a boundary only
  costs speed, never correctness.
- **Prior art**: Flutter's `RepaintBoundary`, browser compositing layers, Qt and GTK's
  invalidation, microui's hashed command regions, Nuklear's skip-if-unchanged frame.
- **Test**: count repainted pixels per frame under `SWAN_DEBUG`; compare a playing DAW's CPU
  in a release build before and after.
