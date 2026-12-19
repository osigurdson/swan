# Native C UI layout engine

## Purpose

Build a small, renderer-independent, Flexbox-inspired native UI layout engine with a simplified Tailwind-like vocabulary. The intended audience includes C programmers, developers coming from the web, and coding agents.

The target application API is:

```c
ui_div_begin(FLEX_COL, P(16), GAP(8));
  ui_text("Settings", TEXT_LG, FONT_BOLD);
  ui_div_begin(FLEX_ROW, GAP(8), ITEMS_CENTER);
    ui_button("Save", BG_BLUE, ROUNDED);
    ui_button("Cancel");
  ui_div_end();
ui_div_end();
```

Indentation is optional. Begin/end calls determine parentage. Components are ordinary C functions; loops and conditionals require no special syntax.

## Development strategy

Build vertical slices, not all infrastructure first. Each milestone must compile, have a runnable example, and pass its acceptance tests before proceeding. Begin with a terminal tree dump, then add a minimal visual harness as soon as rectangles exist. Use that harness throughout subsequent development.

Assumptions: C11 baseline, immediate-mode tree construction, a single UI context initially, logical pixel coordinates represented by floats, no attempt at CSS compatibility, and a renderer-independent layout core. C23 is an optional later simplification. The snippets below are design sketches, not a tested implementation.

## Milestone overview

| Step | Deliverable | Evaluation method |
|---|---|---|
| 0 | Build and API sandbox | Compile and run hello program |
| 1 | Typed style utilities | Inspect resolved styles |
| 2 | Tree and container stack | Run nested UI and inspect tree |
| 3 | Fixed row/column layout | See rectangles in visual harness |
| 4 | Intrinsic and automatic sizing | Resize content and window |
| 5 | Grow, shrink and constraints | Interactive resize demonstration |
| 6 | Alignment and justification | Visual alignment gallery |
| 7 | Dynamic content and wrapping text | Responsive settings panel |
| 8 | Rendering and widget composition | Small usable application |
| 9 | Diagnostics, reliability and documentation | Regression suite and agent exercise |
| 10 | Optional extensions | Individual feature demos |
| T | Themes and widget variants (independent of steps 2–7; can land first) | Same bar in three themes, no code change |

## 0. Establish the build and API sandbox

Create a small repository:

```text
include/ui.h
src/ui.c
src/ui_internal.h
tests/test_ui.c
examples/hello.c
examples/layout_lab.c
Makefile
AGENTS.md
```

Use a conventional compiler and no mandatory external dependencies for the core. Example build commands (adapt paths as files are split):

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Iinclude src/ui.c examples/hello.c -o hello
./hello
cc -std=c11 -Wall -Wextra -Wpedantic -Iinclude src/ui.c tests/test_ui.c -o test_ui
./test_ui
```

Add `make test` and `make demo` targets. Use address and undefined-behaviour sanitizers in a separate debug build where supported.

**Evaluation point 0:** Run a program that initializes a UI context, starts and ends a frame, and prints success. No graphical dependencies are required. Decide whether the header and naming conventions feel natural before proceeding.

## 1. Implement typed style utilities

Style utilities are values, not strings or bit flags. Each describes a single operation. Start with a small enumeration and extend it only when the corresponding feature is implemented.

```c
typedef enum {
    STYLE_NONE, STYLE_DIRECTION, STYLE_WIDTH, STYLE_HEIGHT,
    STYLE_PADDING, STYLE_GAP, STYLE_GROW, STYLE_SHRINK,
    STYLE_ALIGN, STYLE_JUSTIFY
} StyleProperty;

typedef struct {
    StyleProperty property;
    float value;
} StyleOp;

#define FLEX_ROW ((StyleOp){STYLE_DIRECTION, 0})
#define FLEX_COL ((StyleOp){STYLE_DIRECTION, 1})
#define W(n)     ((StyleOp){STYLE_WIDTH, (n)})
#define H(n)     ((StyleOp){STYLE_HEIGHT, (n)})
#define P(n)     ((StyleOp){STYLE_PADDING, (n)})
#define GAP(n)   ((StyleOp){STYLE_GAP, (n)})
#define GROW(n)  ((StyleOp){STYLE_GROW, (n)})
```

Resolve operations into an internal `Style` structure containing direction, alignment, justification, dimensions, constraints, four-sided padding and margin, gap, grow and shrink. Represent dimensions using a mode (`AUTO`, `FIXED`, `FILL`) plus a value. Use a tagged union or additional fields for future operations such as colors, rather than encoding arbitrary data in floats.

Defaults: column direction, auto width/height, zero padding/margin/gap, grow 0, shrink 0, start alignment and justification, minimum zero, maximum unbounded. These are proposed defaults, not CSS defaults. Last utility wins, including overlapping padding utilities. Validate finite values and reject negative dimensions, spacing and flex factors in the initial implementation.

### Public API

```c
void ui_div_begin_impl(const StyleOp *ops, size_t count,
                       const char *file, int line);

#define ui_div_begin(...)                                      \
    ui_div_begin_impl(                                         \
        (StyleOp[]){{STYLE_NONE, 0}, __VA_ARGS__},              \
        sizeof((StyleOp[]){{STYLE_NONE, 0}, __VA_ARGS__})       \
            / sizeof(StyleOp),                                 \
        __FILE__, __LINE__)

void ui_div_end(void);
```

The sentinel allows `ui_div_begin()` with no styles. The compound literal is consumed immediately, never retained by pointer. The `sizeof` operand is not evaluated, so style expressions run only once. Do not rely on the evaluation order of separate utility expressions. Provide direct implementation functions for users who prefer not to use macros.

For widgets with a required text argument and optional style arguments, strict C11 makes empty variadic arguments inconvenient. Initially offer `ui_text("Hello")` and `ui_text_styled("Hello", TEXT_LG)` (and analogous button functions); consider C23 `__VA_OPT__` for a unified spelling later. Do not silently depend on compiler extensions.

### Evaluation point 1

Run a style playground that prints resolved styles for:

```c
ui_div_begin(FLEX_ROW, P(8), P(16), GAP(4));
ui_div_end();
```

Verify row direction, padding 16 and gap 4. Test empty style lists, duplicate properties, invalid values, and a non-StyleOp argument that must fail compilation. Try writing three typical layouts using the public syntax and adjust the vocabulary before implementing layout.

## 2. Construct the element tree and stack

Use contiguous node storage and integer node IDs instead of individually allocated nodes. Reserve a distinct invalid ID. IDs remain valid across reallocations within the current frame, but not across frame resets.

```c
typedef uint32_t NodeId;
typedef struct { float x, y, width, height; } Rect;
typedef struct { float width, height; } Size;

typedef struct {
    NodeType type;
    Style style;
    Rect bounds;
    Size measured;
    NodeId parent, first_child, last_child, next_sibling;
    const char *source_file;
    int source_line;
} Node;
```

Create an implicit root at `ui_frame_begin(width, height)`. Its dimensions are the viewport. Use a stack of node IDs, initially capped at 256 entries with checked overflow. A context owns nodes, stack, scratch memory and error state. A single default context can back the public API initially.

- Begin: allocate node, resolve styles, append to current parent, push node.
- Leaf: allocate and append without pushing.
- End: verify expected node type and pop; never pop the root.
- Frame end: verify that only the root remains, then run layout.

Copy transient text into a frame arena or clearly document its required lifetime. Never retain a raw node pointer across an allocation that can relocate storage. On invalid stack operations, fail the frame with a useful error; avoid silently repairing the tree.

### Evaluation point 2

Run this example with layout still unimplemented:

```c
ui_frame_begin(800, 600);
ui_div_begin(FLEX_COL);
    ui_text("Settings");
    ui_div_begin(FLEX_ROW);
        ui_text("Save");
        ui_text("Cancel");
    ui_div_end();
ui_div_end();
ui_frame_end();
ui_debug_dump_tree();
```

Expected tree:

```text
Root
  Div COLUMN
    Text Settings
    Div ROW
      Text Save
      Text Cancel
```

Test missing end, extra end, mismatched types once a second container type exists, depth overflow, sibling order and large node counts. An unclosed container should report the source location of its begin call. Confirm ordinary loops and reusable C functions construct the expected tree.

## 3. Implement fixed-size row and column layout

This is the first graphical milestone. Implement fixed dimensions, rows, columns, padding and gaps. Add a temporary leaf `ui_box(...)` returning a node ID for tests. Adopt border-box sizing: explicit widths/heights include padding (and eventually borders); margins are outside. Coordinates are relative to the viewport, with the origin at the top left.

Create two internal operations:

```c
Size measure_node(NodeId id, Constraints constraints);
void arrange_node(NodeId id, Rect bounds);
```

At this stage, all demonstration nodes have explicit sizes. For a row, advance x by each child's width, margin and gap; for a column, advance y by its height, margin and gap. Subtract padding from the available content region, clamping the content dimension to zero. Do not add a gap after the final child. Use shared main-axis/cross-axis helpers rather than duplicating row and column algorithms.

### Visual harness

Start with a dependency-free SVG exporter that writes rectangles and labels to a local file viewable in a browser. This is a diagnostic output only; application rendering remains native. Optionally add a tiny SDL or other native window adapter now, using rectangles alone. Keep backend code out of the core. Expose node bounds and a traversal API so the harness can draw outlines, labels and alternating colors.

### Evaluation point 3

```c
ui_frame_begin(400, 200);
ui_div_begin(FLEX_ROW, W(400), H(200), P(10), GAP(8));
    NodeId a = ui_box(W(100), H(30));
    NodeId b = ui_box(W(80), H(40));
ui_div_end();
ui_frame_end();
```

Expected bounds: A `(10,10,100,30)`, B `(118,10,80,40)`.

Export the result and inspect it visually. Change the direction to column: B should move to `(10,48,80,40)`. Test nested fixed containers, empty containers and padding larger than the container. At this point the layout system is usable for fixed-size mockups.

## 4. Add intrinsic and automatic sizing

Introduce leaf measurement callbacks. Use deterministic fake text metrics in headless tests; use real font metrics in the demo when available. A leaf reports its preferred size under supplied constraints.

```c
typedef Size (*MeasureFn)(void *data, Constraints constraints);
```

For a row, preferred content width is the sum of child outer widths plus gaps; preferred height is the maximum child outer height. For a column, reverse these rules. Add container padding, then apply explicit size and constraints. Empty containers have zero intrinsic content size.

Add `W_AUTO`, `H_AUTO`, `W_FULL`, `H_FULL` and margin/padding variants. Fill is resolved against a definite parent content dimension, not during unconstrained intrinsic measurement. Multiple fill children on a main axis each request the full dimension and may overflow; use grow for sharing space. For fill in an auto-sized parent without a definite available size, use intrinsic size during measurement. Cross-axis fill uses the available content dimension during arrangement. Document these simplified rules.

### Evaluation point 4

With fake text metrics of 8 px per character and 16 px height:

```c
ui_div_begin(FLEX_COL, P(8), GAP(4));
    ui_text("Hello");
    ui_text("Native UI");
ui_div_end();
```

Expected preferred outer size: 88 × 52 px (longest text 72 px, two text lines 32 px, gap 4, padding 16). Change either string and observe the container resize. Test empty text, empty containers, fixed dimensions overriding intrinsic size, and fill inside both fixed and automatic parents.

Update the visual harness to display measured size and final bounds separately. Evaluate whether the default automatic sizing feels predictable.

## 5. Implement flex growth, shrinkage and constraints

Add `GROW(n)`, `SHRINK(n)`, `MIN_W(n)`, `MAX_W(n)`, `MIN_H(n)` and `MAX_H(n)`. The main-axis base size is the fixed or measured preferred size. Subtract padding, margins, gaps and base sizes from the available main-axis dimension.

For positive free space, distribute it in proportion to grow weights. For negative free space, distribute the deficit in proportion to shrink weight multiplied by base size. Freeze children at min/max limits and redistribute the remaining space among unfrozen children. Stop when no eligible child remains or the residual is below a small floating-point tolerance. Each redistribution should freeze at least one child or finish. Preserve overflow when constraints prevent a fit; never produce negative dimensions.

### Evaluation point 5

```c
ui_div_begin(FLEX_ROW, W(500), H(80), GAP(10));
    NodeId a = ui_box(W(100), H(40));
    NodeId b = ui_box(W(0), H(40), GROW(1));
    NodeId c = ui_box(W(0), H(40), GROW(2));
ui_div_end();
```

Expected widths: 100, approximately 126.67 and 253.33. Add `MAX_W(100)` to B; expected widths become 100, 100 and 280. Test a separate 150 px row with two 100 px children and `SHRINK(1)` on both: expected widths 75 and 75. Add `MIN_W(90)` to the first: expected widths 90 and 60.

Make the visual lab resizable (or accept viewport dimensions via command line for SVG output). Build a sidebar and expanding content panel. Resize from narrow to wide. Decide whether the grow/shrink defaults and overflow behaviour match expectations before moving on.

## 6. Add alignment and justification

Implement `ITEMS_START`, `ITEMS_CENTER`, `ITEMS_END`, `ITEMS_STRETCH`, `JUSTIFY_START`, `JUSTIFY_CENTER`, `JUSTIFY_END`, and `JUSTIFY_BETWEEN`.

Justification distributes positive main-axis space remaining after flex sizing. Cross-axis alignment positions each child within the content region. Stretch applies to automatically sized children, not explicitly fixed sizes, and respects min/max constraints. Margins participate in alignment. For zero or one child, `JUSTIFY_BETWEEN` falls back to start. Initially treat negative remaining space as zero for alignment.

### Evaluation point 6

Build an alignment gallery with rows and columns, varying child sizes. For a 300 px row with two 50 px children and no gap, verify starting x coordinates:

| Justification | A | B |
|---|---:|---:|
| Start | 0 | 50 |
| Center | 100 | 150 |
| End | 200 | 250 |
| Between | 0 | 250 |

For a 100 px cross-axis region and a 30 px child, verify start 0, centre 35 and end 70. Verify an auto-sized stretched child occupies 100 px. Test alignment with padding, margins, flex growth and explicit cross-axis sizes.

## 7. Handle dynamic content and width-dependent measurement

Rebuild the tree each frame initially. Recalculate layout whenever the viewport or contents change. Introduce measurement constraints distinguishing definite dimensions from unbounded dimensions. Wrapped text must report its height at its assigned width.

Resolve widths and main-axis allocations before measuring width-dependent heights where practical. Propagate resulting height changes to auto-sized ancestors before final positioning. For columns, resolve cross-axis widths before aggregating child heights. For rows, allocate main-axis widths before computing automatic cross-axis height. Nested layouts can require recursive constrained measurement; a single global bottom-up pass followed by a single top-down pass is not sufficient for every tree.

Specify a deterministic fallback for circular or unsupported sizing dependencies, rather than attempting unlimited global convergence. Track measurement call counts. Add caching only after profiling, keyed by node/content identity and measurement constraints.

### Evaluation point 7

Build a settings panel containing a title, a long description, a sidebar, an expanding content area and a fixed-size footer. Resize the window and change the description while running. At narrow widths the paragraph should wrap, become taller and move the footer down without stale bounds. Use a deterministic mock text wrapper in tests: a 20-character string with 10 px character width and 20 px line height occupies 200 × 20 at width 200 and 100 × 40 at width 100. Test nested auto-sized parents, fixed-height overflow and zero available width. Ensure repeated layout of identical input produces identical bounds.

## 8. Integrate rendering and composable widgets

Keep the layout core independent of the graphics API. Generate a render-command buffer containing rectangles, borders, text and images; introduce clipping when implementing overflow. A native backend (SDL, OpenGL, WebGPU or another chosen backend) consumes the commands. Start with one backend only.

Add visual utilities separately from layout utilities: `BG(color)`, `TEXT_COLOR(color)`, `TEXT_LG`, `FONT_BOLD`, `ROUNDED(n)`, and border properties. Colours come from theme roles (milestone T), not raw values. Define consistent units and avoid implicit style inheritance initially unless explicitly documented.

Provide container-specific functions only where behaviour differs:

```c
ui_div_begin(FLEX_ROW, GAP(8));
    ui_button("Save");
    ui_button_begin();
        ui_icon(ICON_CANCEL);
        ui_text("Cancel");
    ui_button_end();
ui_div_end();
```

Both button forms can share the same internal implementation. Use the strict C11 styled variants from step 1 until optional-style macro syntax is finalized. Persistent widget state lives outside the transient node tree and uses stable widget IDs (explicit keys or scoped IDs), not frame-local node indices. For immediate-mode button return values, initially use hit testing against the previous completed frame's bounds with stable IDs; document the first-frame and moved-widget behaviour. Alternatively dispatch callbacks after current-frame layout. Input handling is an adjacent subsystem, not a prerequisite for layout.

### Evaluation point 8

Run a small native application with a header, sidebar, settings form and footer. Use ordinary functions for reusable panels, conditionals for optional content, and loops for lists. Verify that changing text, adding rows and resizing the window produces correct geometry. If input is implemented, test button clicks and stable IDs when list items are inserted or removed. Evaluate whether the public API remains pleasant without HTML, CSS or a separate component language.

## 9. Harden the engine and document the contract

Expose diagnostics:

```c
ui_debug_dump_tree();
ui_debug_draw_bounds(true);
ui_debug_validate();
```

Report source locations for invalid begin/end pairs, invalid styles, stack overflow and unsupported layout combinations. Include node IDs, preferred sizes, resolved styles and final bounds in tree dumps. Add allocation-failure handling and document error recovery. Reuse frame arena capacity to reduce allocations. Ensure frame-local handles and strings have clear lifetimes.

Split the implementation only when useful:

```text
include/ui.h
src/ui.c
src/ui_style.c
src/ui_tree.c
src/ui_layout.c
src/ui_widgets.c
src/ui_debug.c
src/ui_render.h
tests/test_style.c
tests/test_tree.c
tests/test_layout.c
examples/hello.c
examples/layout_lab.c
examples/settings.c
AGENTS.md
```

Test numerical bounds with floating-point tolerances. Add regression tests for empty trees, nested containers, margins, constraints, overflow, repeated frames, invalid stack operations and large layouts. Generate randomized valid trees and verify finite, nonnegative dimensions, deterministic results and termination. Do not assert all children fit inside their parents: overflow is permitted by design. Run sanitizers and benchmark repeated frames at several node counts before optimizing.

Write `AGENTS.md` with the supported utility vocabulary, defaults, units, sizing precedence, lifetime rules, begin/end pairing, optional-style conventions, build/test instructions and complete working examples. Avoid documenting features that do not exist.

### Evaluation point 9

Give a coding agent only the public header, AGENTS.md and examples. Ask it to build a dashboard with a fixed sidebar, responsive content panel, nested rows and columns, and reusable widgets. Compile and inspect the output. Record any invented utilities, incorrect stack usage or confusing defaults and improve the contract. Repeat with a human familiar with web development but relatively new to C, if available.

## T. Themes and widget variants

This milestone does not depend on the flex engine and can land before step 2. It uses swan's naming (`swan_*` functions, `SWAN_*` style macros, `ui` as the first argument), which the rest of this plan will adopt.

The model is DaisyUI's: an app says what a thing *is* (a primary button, a card, a warning) and the theme decides how it looks. Apps pick roles, not colours. Switching theme re-skins every app and every built-in widget with no code change. That suits panels: a user downloads a bar and makes it match their desktop by name.

### Roles

| Role | Use |
|---|---|
| `PRIMARY`, `SECONDARY`, `ACCENT`, `NEUTRAL` | Emphasis and brand |
| `BASE_100`, `BASE_200`, `BASE_300` | Window background, raised surfaces, borders and wells |
| `INFO`, `SUCCESS`, `WARNING`, `ERROR` | Status |

Every role has a paired content colour (DaisyUI's `primary-content`, `base-content`), which is the readable text and icon colour on that background. A widget drawn on a role uses its content colour automatically, so text stays legible in every theme. `SWAN_MUTED` is base content at reduced contrast, for secondary text. This is the one deliberate case of implied text colour; containers still don't pass styles down to their children.

### Variants and sizes

Widgets take a role plus variant and size modifiers:

- Variants: solid (default), `SWAN_OUTLINE`, `SWAN_GHOST`, `SWAN_SOFT`.
- Sizes: `SWAN_XS`, `SWAN_SM`, default, `SWAN_LG`. A size sets padding, corner radius and font size together.

Hover, pressed and disabled states are derived from the role colour, for example by mixing it 10–20% toward its content colour. Themes don't specify them, which keeps a theme to about 20 values.

```c
if (swan_button_styled(ui, "Save", SWAN_PRIMARY)) save(app);
if (swan_button_styled(ui, "Cancel", SWAN_GHOST)) close(app);
if (swan_button_styled(ui, "Delete", SWAN_ERROR, SWAN_OUTLINE, SWAN_SM)) ...

swan_badge(ui, "3", SWAN_ACCENT);
swan_progress(ui, bar->cpu, SWAN_WARNING);

swan_card_begin(ui, SWAN_P(3), SWAN_GAP(2));
  swan_label_styled(ui, "Battery", SWAN_MUTED);
  swan_label_styled(ui, "87%", SWAN_TEXT_LG, SWAN_FONT_BOLD);
  swan_progress(ui, 87, SWAN_SUCCESS);
swan_card_end(ui);
```

Containers use the base levels: `swan_div_begin(ui, SWAN_ROW, SWAN_BASE_200)`. Until step 2 lands, the same roles apply to today's `swan_row_begin`, `swan_label`, `swan_button` and `swan_battery`.

### Colour values

A colour in a style operation is a tagged value: a theme role (resolved at draw time) or a raw colour (`SWAN_RGB(0x1e1e2e)`). This is the reason for the tagged union in step 1. Raw colours are an escape hatch; examples, README and AGENTS.md teach roles first. Building blocks such as `swan_fill` and `swan_text` gain a way to resolve a role (for example `swan_color(ui, SWAN_SUCCESS)`) so custom components follow the theme too.

### Themes

A theme is a plain struct: the role colours and their content colours, plus a corner radius and a border width. Built-in themes are named:

```c
struct swan_app app = {
    .draw = draw,
    .theme = "nord",   /* NULL means the default dark theme */
};
```

The `SWAN_THEME` environment variable overrides the app's choice, so `SWAN_THEME=light ./bar` works without rebuilding. An app can also pass its own `struct swan_theme`. Start with a small set: `dark` (the default, matching today's colours), `light`, and two or three popular desktop palettes. Each theme is about 100 bytes, so ten themes stay well under 1 KB against the ~75 KB release budget. Theme values may be adapted from DaisyUI (MIT) with attribution in `LICENSE`, or written fresh.

### Migration

- `src/swan.c` background, button, hover, pressed, border and text constants become `BASE_100`, `NEUTRAL`, derived states, `BASE_300` and base content.
- `components/battery.c` green, yellow and red become `SUCCESS`, `WARNING` and `ERROR`; the empty outline uses base content.
- Golden images for the default theme should not change. Add golden images for one other theme.

### Evaluation point T

Run the same bar example under `dark`, `light` and one desktop palette by changing only `SWAN_THEME`. Every label stays readable, button states are visible, and the battery's states still read as good, low and critical. Ask a coding agent to restyle a small app using only AGENTS.md; it should reach for roles and variants, not invent colour utilities or raw hex values. Check the release binary size before and after.

## 10. Extend only after the core is stable

Implement each extension as an independent milestone with a demo and numerical tests:

- Wrapping (`WRAP`): break children into lines, measure each line and align lines.
- Absolute positioning (`ABSOLUTE`, `TOP(n)`, `LEFT(n)`): exclude positioned children from normal flow and define their containing block.
- Overflow and scrolling (`OVERFLOW_HIDDEN`, `OVERFLOW_SCROLL`): separate viewport and content bounds, clipping and scroll offsets; coordinate hit testing with clipping.
- Aspect ratio and percentage dimensions: specify definite-size requirements and constraint precedence.
- Grid (`GRID`, `COLS(n)`): begin with equal-width tracks, then add explicit track sizes only if needed.

Evaluation examples: a wrapping toolbar, an overlay badge, a scrolling list, a responsive image and a card grid. Each must run independently without regressing the earlier examples.

## Estimated implementation size

These estimates are planning ranges, not measured code counts. They exclude backend integration, text shaping, input systems and tests.

| Scope | Approximate C LOC |
|---|---:|
| Style system, tree and stack | 200–350 |
| Fixed layout and intrinsic sizing | 200–350 |
| Flex distribution and alignment | 200–400 |
| Dynamic measurement and constraints | 200–400 |
| Diagnostics and reliability | 100–250 |
| Optional extensions | 300–700+ |

The fixed-layout visual demonstration should be possible within roughly 400–700 lines of core C. A more complete engine may require 900–1,750 lines before optional extensions. Actual complexity depends heavily on nested measurement rules and supported sizing combinations.

## Definition of done

The initial release is complete when steps 0–9 have passed their evaluation points, the native settings example works, the headless tests pass, the public API is documented, and layout construction requires no renderer-specific code. Steps 0–3 provide the earliest useful opportunity to evaluate syntax and geometry; there is no need to wait for a complete widget toolkit.
