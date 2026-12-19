# swan: Tailwind consistency plan

Status (2026-12-19) — implemented in 0.2.0. The proposal below records the 0.1 baseline.
Spacing, text sizes and named radii follow Tailwind 4. Use `_PX` for exact dimensions
and spacing. Custom `SWAN_ROUNDED(n)` still takes pixels. Existing labels moved from
SM to XS and XL to 2XL to keep their rendered sizes.

Keep the 8 px gap and window padding so small panels work without extra styles.
Keep compact widget sizes, `SWAN_CENTER` and theme-specific `SWAN_MUTED`.
The fresh-agent sysmon comparison remains open.

## 1. Why

Agents write Tailwind well because they've seen millions of examples. swan can't get into model
weights for years (and they'd go stale), so the next best thing is to look like something that's
already there. The colours and widget variants already match DaisyUI. The trap is the numbers:
an agent that thinks `p-4` writes `SWAN_P(4)` and gets 4 px instead of 16. `swan.h` warns about
this, but a warning loses to habit.

## 2. Where swan differs today

| | Tailwind / DaisyUI | swan now |
|---|---|---|
| Spacing and sizes | `p-2`, `gap-2`, `w-40`: 4 px units | `SWAN_P(8)`, `SWAN_GAP(8)`, `SWAN_W(160)`: pixels |
| Default gap in a row or column | 0 | 8 px |
| Window padding | none | 8 px |
| Text sizes | xs 12, sm 14, base 16, lg 18, xl 20, 2xl 24 | default 14, `SM` 12, `LG` 18, `XL` 24 |
| Corner rounding | `rounded-sm`, `rounded-lg`, ... (named) | `SWAN_ROUNDED(8)` (pixels) |
| Bold | `font-bold` | `SWAN_BOLD` |
| Secondary text | `text-base-content/60` | `SWAN_MUTED` |
| Centring both ways | `justify-center items-center` | `SWAN_CENTER` |

Already the same: `W_FULL`, `H_FULL`, `GROW`, `FLEX_1`, `JUSTIFY_*`, `ITEMS_*`, `ROUNDED_FULL`,
`TEXT_LEFT` / `CENTER` / `RIGHT`, the colour names (`SWAN_BG(SWAN_BASE_200)` is `bg-base-200`,
`_CONTENT` colours applied automatically), and the button variants (`SWAN_SM`, `SWAN_LG`,
`SWAN_OUTLINE`, `SWAN_GHOST`, `SWAN_DISABLED` are `btn-sm`, `btn-lg`, `btn-outline`,
`btn-ghost`, `btn-disabled`).

## 3. Proposal: same macros, Tailwind's meaning

The rule for agents becomes one line: **`SWAN_X(n)` is Tailwind's `x-n`, and colours are
DaisyUI's.** Styles stay macros, so a typo is still a compile error.

- **Spacing and sizes in Tailwind units:** `SWAN_P(2)` is 8 px, `SWAN_W(40)` is 160 px. Halves
  work (`SWAN_P(1.5)` is 6 px), as in Tailwind; the style value is already a float. Tailwind 4
  accepts any multiple, so every `n` is valid.
- **Arbitrary pixels**, Tailwind's `w-[70px]`: a pixel form such as `SWAN_W_PX(70)`.
- **Text sizes:** `SWAN_TEXT_XS` 12, `SM` 14, `BASE` 16, `LG` 18, `XL` 20, `2XL` 24. swan's
  default stays 14 (`SM`), which suits panels; the guide says so.
- **Rounding by name:** `SWAN_ROUNDED_SM`, `_MD`, `_LG`, `_XL`, `_2XL`, `_FULL`, with
  Tailwind's sizes. Keep a pixel form for custom components.
- **Names:** `SWAN_FONT_BOLD` for `font-bold`. `SWAN_MUTED` can stay as swan's own colour; say
  in `swan.h` that it's `text-base-content/60`.
- **Defaults:** gap 0 like Tailwind, or keep 8 px? See section 5.

## 4. Doing it

1. **Rescale with identical pixels.** Convert every numeric style (about 190 in `examples/`,
   `components/`, the starters and `~/dev/scratch/swantest`) with a script: `SWAN_P(8)` becomes
   `SWAN_P(2)`. 44 of them aren't multiples of 4: use halves where they work (6 px is 1.5),
   otherwise the pixel form. Nothing should look different, so the golden images in
   `tests/golden/` must not change. That's the test.
2. **Named sizes.** Add the text and rounding names, and move uses over. Changing `SM` from 12 to
   14 changes pixels: regenerate the goldens deliberately and look at them.
3. **Defaults,** if section 5 decides to change them, as their own step with their own golden
   update.
4. **Docs.** The top of `swan.h`, the README and the agent guide (`cli/templates/AGENTS.md`)
   lose their warnings about units and gain the one-line rule.
5. **Check.** Give a fresh agent session the same task before and after (the sysmon panel), and
   compare build attempts and how close the layout is to what it meant.

## 5. Open questions

- **Default gap and window padding.** Tailwind's 0 is consistent, and agents writing Tailwind add
  `gap-2` by habit. swan's 8 px makes bare code look right. Leaning towards Tailwind's 0, since
  consistency is the point, but it makes every existing layout tighter until it's given gaps.
- **Tailwind 3 or 4?** The spacing scale is the same. Rounding names moved (`rounded-sm` is 2 px
  in 3 and 4 px in 4). Models know 3 better today; 4 is current. Pick one and say which in `swan.h`.
- **Button and progress sizes.** swan's are 24, 32 and 40 px high (`sizes[]` in `src/ui.c`).
  Check DaisyUI's current `btn-sm` / `btn` / `btn-lg` and match them or document the difference.
- **This is a breaking change.** Fine while swan is pre-1.0 with no outside users: do it before
  anyone depends on the numbers, and bump to 0.2.0 so pinned projects keep 0.1.x.

## 6. Not chosen, for now

**Class strings:** `swan_row(ui, "p-2 gap-2 bg-base-200 rounded-lg")`. Exactly what agents know,
with no rule to learn at all. Against it: typos show up when the app runs instead of when it
compiles, strings need parsing (cacheable), and it's a much bigger change. Worth revisiting if
section 4's check shows agents still stumbling on the macros.
