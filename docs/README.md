# Swan books

[The Swan book](book.pdf) introduces the library through working C programs.
[Learning Swan](swan-tutorial.pdf) is the shorter tutorial and quick reference.

## Rebuild

Run these commands from the repository root with the normal Swan build
dependencies, Python 3, Pillow, ReportLab and pdfLaTeX installed.

```sh
python3 docs/figures.py
python3 docs/tutorial/build.py
cd docs
pdflatex -halt-on-error book.tex
pdflatex -halt-on-error book.tex
```

The renderers compile the examples with Swan's headless frame code. The search
figure replays Tab, typing `cal` and Enter. Screenshots that show the clock,
load or battery can vary between runs. Check the result against the surrounding
text when updating a listing.
