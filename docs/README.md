# The Swan book

[The Swan book](book.pdf) introduces the library through working C programs.

## Rebuild

Run these commands from the repository root with the normal Swan build
dependencies, Python 3, Pillow and pdfLaTeX installed.

```sh
python3 docs/figures.py
cd docs
pdflatex -halt-on-error book.tex
pdflatex -halt-on-error book.tex
```

The figure script compiles the examples in `tutorial/src/` and `listings/`
with Swan’s headless frame code in `tutorial/shot.c`. It also draws the short
steps in `tutorial/steps/`, which hold only the lines the book shows. The search
figure replays Tab, typing `cal` and Enter. Screenshots that show the clock,
load or battery can vary between runs. Check the result against the surrounding
text when updating a listing.

The shaders are built and drawn by `cli/swan`, so their figures also need slangc
and a Vulkan driver. To draw only some figures, give parts of their names, such as
`python3 docs/figures.py pond gpu-`.
