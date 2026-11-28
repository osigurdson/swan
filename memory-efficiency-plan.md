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
