# The Swan book

[The Swan book](https://osigurdson.github.io/swan/book.pdf) introduces the library through working C programs.

## Rebuild

The PDF isn't in git. GitHub builds it for each pull request that changes the book, where it is
under Artifacts on the page of the Pages run, and publishes it when that lands on main. To see
it before that, run this from the repository root with [Typst](https://typst.app) installed. It
writes `.build/book.pdf`:

```sh
make book
```

The screenshots are in git, since drawing them needs a GPU. When Swan or an example looks
different, draw them again and commit those that changed. That needs the normal Swan build
dependencies, Python 3 and Pillow:

```sh
python3 docs/figures.py
```

`book.typ` is the text and `book-style.typ` the look. The fonts that Typst doesn’t have
built in are in `fonts/`, with their licenses.

The figure script compiles the examples in `tutorial/src/` and `listings/`
with Swan’s headless frame code in `tutorial/shot.c`. It also draws the short
steps in `tutorial/steps/`, which hold only the lines the book shows. The search
figure replays Tab, typing `cal` and Enter. Screenshots that show the clock,
load or battery can vary between runs. Check the result against the surrounding
text when updating a listing.

The shaders are built and drawn by `cli/swan`, so their figures also need slangc
and a Vulkan driver. To draw only some figures, give parts of their names, such as
`python3 docs/figures.py pond gpu-`.
