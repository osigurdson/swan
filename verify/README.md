# Checks with CBMC

[CBMC](https://diffblue.github.io/cbmc/) turns C into a formula and looks for any input that breaks an assertion.
Where the code has no loops and it finds none, there is none, as far as the assumptions below hold. This is for work
on Swan itself: apps don't get it, and `make test` and `make check` don't need it.

```sh
make verify          # all of them
make verify-canvas   # which pixels drawing can change: canvas_bounds and canvas_rect
```

The report is printed, and kept in `.build/verify/canvas/report.txt` with CBMC's output beside it. Each result has
its assumptions, its time and memory, and, if there is a counterexample, the values and the command to get it again.

## Getting CBMC

The version is fixed, at 5.95.1, as another one may check other things. Ubuntu 24.04 has it:

```sh
sudo apt-get install cbmc
```

Elsewhere, run the checks in a container (`docker` works too):

```sh
podman run --rm -v "$PWD:/swan" -w /swan docker.io/library/ubuntu:24.04 sh -c \
  'apt-get update && apt-get install -y --no-install-recommends cbmc gcc git libc6-dev python3 && python3 verify/run.py canvas'
```

In a git worktree the report then has no revision, as the container sees only this folder.

`CBMC=PATH make verify` uses another copy of that version. Without it the checks fail; they are never skipped.

## What is checked

`canvas-bounds.c` is compiled with the real `src/core/canvas.c`.

- **`canvas_bounds`, proved under contract.** For every canvas, rectangle, limit and clip, the result is exactly the
  pixels in all of them. The contract, in `canvas.h`, is that `x + w` and `y + h` fit in an `int`.
- **`canvas_rect`, proved.** It makes rectangles of an app's sizes, and for any four floats they fit that contract.
- **Not checked:** the callers that change a rectangle in between, which the report lists; that pixels are
  written inside the buffer; and rounded corners. CBMC and its models of the maths functions are trusted.

Each suite also shows that its checks can fail: it runs without the contract, which has to overflow; it reaches each
kind of overlap, so the contract isn't impossible; and it puts mistakes in a copy of the source, which have to be found.

The first run found that an app could break the contract. `sw_fill` with a width of `INT_MAX`, to fill all that is to
the right, drew nothing, as the sum overflowed. `canvas_rect` is the fix, and `test_far_shapes` in `tests/ui-test.c`
is the test for it.

## Adding one

1. Write what the function is for in plain words, and assert that, in wider arithmetic. Don't repeat its code.
2. Look up in the callers what you assume, and write it in the header. Never assume what you want to prove.
3. Add it to `SUITES` in `run.py`, with goals to reach and at least one mistake that it has to find.
4. If it finds a real defect, fix that in the code and add a normal test. If the harness was wrong, keep the case
   that showed it.

A check that runs out of time is inconclusive, which counts as a failure. Two small ones are often much quicker than
one: rows and columns together took over a minute, and take a second each apart.
