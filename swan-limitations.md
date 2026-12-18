# Swan limitations

Notes to come back to, written 13 December 2026 against `d5e9edb`. The identity notes below describe the original bug.

## Widget identity (resolved 17 December 2026)

Swan now uses scoped call sites. Use `swan_key(ui, item.id)` for changing
collections. The original reproduction below applies to the earlier revision.

A widget's ID is its position in the frame's node list (`add_node` in `src/ui.c`). Every
container, label, spacer and widget takes the next number. `swan.h` says buttons are told apart by
call order, but it's the order of *all* nodes, not only buttons.

A click spans at least two frames. Press stores the ID under the pointer, release compares it, and
the next `draw` returns true from the button that now has that ID. If the tree changes in between,
for example because `poll` read new data, the ID can mean a different widget.

Reproduced headless with swan's layout and hit testing, and the press and release steps copied
from `pointer_button` in `src/swan.c`. The window is a header row above three buttons, taken from
a longer list:

```c
swan_row(ui, SWAN_H(20)) {
    swan_label(ui, "items");
    if (banner) {
        swan_label(ui, "syncing");
    }
}
for (int i = first; i < first + 3; i++) {
    if (swan_button(ui, items[i])) { clicked = items[i]; }
}
```

| What changes during the click on `alpha` | Result |
|---|---|
| Nothing | `alpha` |
| List moves by one (`first = 1`) between press and release | **`bravo`** |
| List moves by one after release, before the next `draw` | **`bravo`** |
| The header's second label appears; no button moves | **click lost** |

This needs no scrolling. A process list sorted by CPU with a "kill" button per row would be
enough: a re-sort during a click could act on the wrong process. It gets more likely with
scrolling and virtualised lists, and anything else that keeps state per widget (a text field's
caret, a scroll offset, focus) needs a stable ID too.

### Possible fixes (not tried)

| Option | For | Against |
|---|---|---|
| Explicit key, such as `SWAN_KEY(pid)` | Right for lists; fits the style arguments, like `SWAN_CACHE` | The app has to remember it |
| Hash of the label and parent | Automatic | `-`, `+`, `M` repeat; a changing label (Play/Stop) changes the ID |
| Source line, via the macro | Stable when other widgets come and go | Loops still need a key; no help to `_with` callers |
| Order among buttons within the parent | Small change; fixes the lost click above | Doesn't fix lists |

Suggested starting point: the default ID is the parent's ID plus the order among widgets in that
parent, and `SWAN_KEY` overrides it on a widget or a container. A keyed row then gives its
children stable IDs, so a list needs one key per row.

Questions to settle: what happens with two equal keys (swan's habit is to abort with a message),
and whether a widget that moves mid-click should still fire. Each row of the table should become
a test in `tests/ui-test.c`.

## Scrolling and long lists

- Scroll events arrive and are ignored (`pointer_axis` in `src/swan.c` is empty).
- There's no scroll container, stored offset or scrollbar.
- A long list should only build its visible rows, which needs stable IDs first.
- Scrolling changes every pixel in the list, so `SWAN_CACHE` won't help. Measure CPU on a large,
  high-resolution window.

## Keyboard and text

- Single-line fields now support keyboard editing, focus, selection and key repeat.
- Plain text clipboard operations are limited to the first line and PIPE_BUF bytes.
- Editing moves by UTF-8 code point. Compose sequences, IMEs, grapheme navigation
  and glyphs outside the built-in font subset remain future work.

## Other

- Wayland only.
- No accessibility support seen in `swan.h`.

## Order to tackle

1. Stable widget IDs (done).
2. A scroll container.
3. Keyboard focus and a one-line text field (done).

A launcher (a filter box over a scrolling list) would exercise all three. Re-check binary size,
memory and scrolling CPU afterwards.
