#!/usr/bin/env python3
"""Build docs/swan-tutorial.pdf.

Every listing is read from src/, and every screenshot is that same program
rendered headless (shot.c stands in for the window), so the two can't drift.

    pip install reportlab pillow
    python3 docs/tutorial/build.py
"""
import os
import re
import subprocess
import tempfile
from pathlib import Path
from xml.sax.saxutils import escape

from PIL import Image as PILImage
from reportlab.lib import colors
from reportlab.lib.pagesizes import A4
from reportlab.lib.styles import ParagraphStyle
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.platypus import (BaseDocTemplate, CondPageBreak, Frame, Image,
                                KeepTogether, PageBreak, PageTemplate,
                                Paragraph, Preformatted, Spacer, Table,
                                TableStyle)
from reportlab.platypus.tableofcontents import TableOfContents

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
OUT = HERE.parent / "swan-tutorial.pdf"

# How many times to call poll before the screenshot, where once isn't enough.
POLLS = {"meter": 60, "panel": 30, "cache": 42}


def mono_fonts():
    """JetBrains Mono (swan's own face) if it's installed, else Courier."""
    base = Path("/usr/share/fonts/TTF")
    faces = {"Mono": "Regular", "Mono-Bold": "Bold"}
    paths = {n: base / f"JetBrainsMonoNerdFont-{s}.ttf" for n, s in faces.items()}
    if not all(p.exists() for p in paths.values()):
        return "Courier", "Courier-Bold"
    for name, path in paths.items():
        pdfmetrics.registerFont(TTFont(name, str(path)))
    return "Mono", "Mono-Bold"


MONO, MONO_BOLD = mono_fonts()
INK = colors.HexColor("#1e1e24")
BLUE = colors.HexColor("#2f5fc4")
GREY = colors.HexColor("#6b6b76")
PAPER = colors.HexColor("#f4f4f6")

BODY = ParagraphStyle("body", fontName="Helvetica", fontSize=10.5,
                      leading=15, spaceAfter=7, textColor=INK)
H1 = ParagraphStyle("h1", parent=BODY, fontName="Helvetica-Bold", fontSize=19,
                    leading=24, spaceAfter=10)
H2 = ParagraphStyle("h2", parent=BODY, fontName="Helvetica-Bold", fontSize=12.5,
                    leading=17, spaceBefore=8, spaceAfter=5, textColor=BLUE)
BULLET = ParagraphStyle("bullet", parent=BODY, leftIndent=16, bulletIndent=4,
                        spaceAfter=3)
CAPTION = ParagraphStyle("caption", parent=BODY, fontSize=8.5, leading=11,
                         textColor=GREY, alignment=1)
CODE = ParagraphStyle("code", fontName=MONO, fontSize=8, leading=10.6,
                      textColor=INK, backColor=PAPER, borderPadding=7,
                      leftIndent=7, rightIndent=7, spaceBefore=8, spaceAfter=14)
CELL = ParagraphStyle("cell", parent=BODY, fontSize=9, leading=12, spaceAfter=0)


def rich(text):
    """`code` and **bold** in otherwise plain text."""
    text = escape(text)
    text = re.sub(r"`([^`]+)`",
                  rf'<font name="{MONO}" size="9">\1</font>', text)
    return re.sub(r"\*\*([^*]+)\*\*", r"<b>\1</b>", text)


story = []


def p(*paragraphs):
    story.extend(Paragraph(rich(t), BODY) for t in paragraphs)


def bullets(*items):
    story.extend(Paragraph(rich(t), BULLET, bulletText="•") for t in items)
    story.append(Spacer(1, 6))


def h2(text):
    story.append(CondPageBreak(90))
    story.append(Paragraph(rich(text), H2))


def code(text):
    story.append(Preformatted(text.strip("\n").expandtabs(8), CODE))


def chapter(title):
    if story and not isinstance(story[-1], PageBreak):
        story.append(PageBreak())
    story.append(Paragraph(escape(title), H1))


def table(rows, widths, mono_first=True):
    cells = [[Paragraph(rich(f"`{c}`" if mono_first and i == 0 and r else c),
                        CELL) for i, c in enumerate(row)]
             for r, row in enumerate(rows)]
    t = Table(cells, colWidths=widths, repeatRows=1, hAlign="LEFT")
    t.setStyle(TableStyle([
        ("BACKGROUND", (0, 0), (-1, 0), PAPER),
        ("LINEBELOW", (0, 0), (-1, -1), 0.4, colors.HexColor("#d5d5da")),
        ("VALIGN", (0, 0), (-1, -1), "TOP"),
    ]))
    story.extend([t, Spacer(1, 10)])


def screenshot(name, shots):
    path = shots / f"{name}.png"
    w, h = PILImage.open(path).size
    # Rendered at 3x; one logical pixel is 0.75 pt, as in CSS.
    story.append(KeepTogether([
        Image(str(path), width=w / 3 * 0.75, height=h / 3 * 0.75),
        Spacer(1, 3),
        Paragraph(f"{name}.c, rendered in the dark theme", CAPTION),
        Spacer(1, 8),
    ]))


def listing(name):
    story.append(CondPageBreak(140))
    story.append(Paragraph(f"<b>{name}.c</b>", BODY))
    code((HERE / "src" / f"{name}.c").read_text())


def program(name, shots):
    screenshot(name, shots)
    listing(name)


def render(tmp):
    """Compile each program against the library sources and save a PNG."""
    subprocess.run(["make", "-s", "-C", str(ROOT), "all"], check=True)
    library = ["ui", "edit", "layout", "themes", "canvas", "tiny-font"]
    sources = [HERE / "shot.c", *sorted((ROOT / "components").glob("*.c")),
               *(ROOT / "src" / f"{s}.c" for s in library),
               ROOT / ".build/generated/font-default.c"]
    env = {k: v for k, v in os.environ.items() if k != "SWAN_THEME"}
    for src in sorted((HERE / "src").glob("*.c")):
        name = src.stem
        exe, raw = tmp / name, tmp / f"{name}.raw"
        subprocess.run(["cc", "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                        f"-I{ROOT}/include", f"-I{ROOT}/src",
                        f"-I{ROOT}/.build/generated", "-o", exe, src,
                        *sources, "-lm"], check=True)
        subprocess.run([exe], check=True, env={
            **env, "SHOT_OUT": str(raw),
            "SHOT_POLLS": str(POLLS.get(name, 1))})
        header, pixels = raw.read_bytes().split(b"\n", 1)
        size = tuple(map(int, header.split()))
        PILImage.frombytes("RGBA", size, pixels, "raw", "BGRA") \
            .convert("RGB").save(tmp / f"{name}.png")


class Doc(BaseDocTemplate):
    def afterFlowable(self, flowable):
        if isinstance(flowable, Paragraph) and flowable.style is H1:
            text = flowable.getPlainText()
            key = f"ch{abs(hash(text))}"
            self.canv.bookmarkPage(key)
            self.canv.addOutlineEntry(text, key, 0)
            self.notify("TOCEntry", (0, escape(text), self.page, key))


def footer(canvas, doc):
    if doc.page == 1:
        return
    canvas.setFont("Helvetica", 8)
    canvas.setFillColor(GREY)
    canvas.drawString(62, 32, "Learning swan")
    canvas.drawRightString(A4[0] - 62, 32, str(doc.page))


def write(shots):
    story.append(Spacer(1, 90))
    story.append(Paragraph("Learning swan", ParagraphStyle(
        "title", parent=H1, fontSize=34, leading=40)))
    p("A hands-on tutorial for building small Wayland panels in plain C, "
      "from a single label to a working status panel.")
    story.append(Spacer(1, 24))
    screenshot("panel", shots)
    story.append(Spacer(1, 24))
    toc = TableOfContents()
    toc.levelStyles = [ParagraphStyle("toc", parent=BODY, spaceAfter=1)]
    story.append(toc)

    chapter("Before you start")
    p("swan is a small C11 library for Wayland panels. You write a state "
      "struct and two functions, and swan opens a window, lays out your "
      "widgets and paints them on the CPU. Swan opens ordinary Wayland windows.",
      "You should be comfortable with C structs, pointers and `snprintf`. "
      "You don't need to know Wayland. If you have used Tailwind CSS, the "
      "layout names will look familiar; the colour names follow DaisyUI.")
    h2("What you need")
    bullets("A Wayland session and a checkout of swan.",
            "A C compiler, `make`, `pkg-config`, `python3`, "
            "`wayland-client`, `xkbcommon`, `wayland-protocols` and `wayland-scanner`.",
            "Optional: `inotifywait`, so that `--watch` reacts faster.")
    h2("Set up a project")
    p("From the swan checkout, install the `swan` command. It is a link in "
      "`~/.local/bin`, so that directory needs to be on your `PATH`. Then "
      "make a folder for your own apps:")
    code("""
cd ~/dev/scratch/swan            # wherever your checkout is
make install-cli
swan init ~/myuis --link "$PWD"  # a new project with a starter bar.c
cd ~/myuis
swan doctor                      # reports anything that's missing
swan run bar.c --watch
""")
    p("A window with a clock and a button appears. Edit `bar.c`, save, and "
      "swan rebuilds and restarts it. If a build fails, the previous version "
      "keeps running.",
      "A project is a folder with one app per `.c` file. For each chapter, "
      "run `swan new NAME`, replace the generated file with the listing, and "
      "run `swan run NAME.c --watch`. The sources are also in "
      "`docs/tutorial/src/` in the checkout.")
    h2("Tiling compositors")
    p("Hyprland tiles new windows, which ignores the size your app asks for. "
      "Float each tutorial window to see it as pictured, changing the name "
      "to match the app:")
    code("windowrule = float, class:^(hello)$")

    chapter("1. Your first window")
    p("Save this as `hello.c` in your Swan project.")
    program("hello", shots)
    h2("Run your first window")
    code("swan run hello.c")
    p("Run this in your project directory. A window opens showing “Hello, Swan!” "
      "Close the window to return to the terminal.")
    story.append(PageBreak())
    h2("See changes as you save")
    code("swan run hello.c --watch")
    p("Change the greeting to your name and save `hello.c`. Swan rebuilds "
      "and restarts the app with your new greeting. If compilation fails, "
      "the previous version keeps running. Fix the error and save again. "
      "Press `Ctrl+C` in the terminal to stop watching.")
    h2("Build a release")
    code("""swan build hello
ls -lh hello
./hello""")
    p("`swan build hello` creates an optimised, standalone program called "
      "`hello` next to `hello.c`. Run it with `./hello`. You can copy it to "
      "another compatible Linux system running Wayland and run it there "
      "without installing Swan.")
    h2("Try it")
    p("Add a second label. Then give one of them `SWAN_TEXT_2XL` and "
      "`SWAN_FONT_BOLD` as extra arguments.")

    chapter("2. State, buttons and text")
    p("Save this as `counter.c` and run `swan run counter.c`. Click Up twice, "
      "then Down three times. What value do you see?")
    program("counter", shots)
    h2("How it works")
    p("Whenever the window needs redrawing, Swan calls `draw` and passes "
      "a pointer to the app's state as `data`.")
    p("`snprintf` writes the label into `text`, replacing `%d` with the count. "
      "`sizeof text` limits the output to 32 bytes including the terminating zero.")
    p("`swan_row` places the widgets inside its braces side by side. Here, "
      "`SWAN_ITEMS_CENTER` centres Up and Down vertically in the row. "
      "See Chapter 4, Layout, for more on arranging widgets.")
    p("On the frame after a click, "
      "the corresponding `swan_button` returns true. The label still has the "
      "old value, so Swan draws again to show the new count.")
    h2("Try it")
    p("The count ends at zero. Down still accepts clicks there, but the inner "
      "`if` prevents subtraction. Replace the whole Down block to dim the "
      "button and ignore clicks at zero.")
    code("""if (swan_button(ui, "Down", SWAN_DISABLED(state->count == 0))) {
  state->count--;
}""")

    chapter("3. Reading the clock with poll")
    p("Real panels show things that change. swan splits that into two jobs:")
    table([["Function", "Job"],
           ["poll", "Read the system (time, files, devices) into your state. "
            "Return true if something visible changed."],
           ["draw", "Show the state. Don't read the system here."]],
          [70, 400])
    program("clock", shots)
    h2("How it works")
    bullets("`state` is a pointer to anything you like. swan passes it to "
            "both functions and never looks inside.",
            "`poll` runs once before the first draw, then every `poll_ms` "
            "milliseconds. Set both or neither: swan refuses to start with "
            "only one.",
            "Returning false means no redraw. The clock polls four times a "
            "second but draws once a second. `next` starts zeroed, so "
            "`memcmp` can compare the whole struct.",
            "`swan_col` stacks its children. `SWAN_H_FULL` makes it fill the "
            "window and `SWAN_CENTER` centres the children both ways.")
    p("`draw` also runs after input, so it can run at times that have "
      "nothing to do with your poll interval. That is why reading the system "
      "belongs in `poll`. A slow `poll` holds up the window, since both run "
      "on one thread.")
    h2("Try it")
    p("Drop the seconds. How often does the window need to redraw now? Run "
      "it with `SWAN_DEBUG=1` and check: each frame is logged along with "
      "what caused it.")

    chapter("4. Layout")
    p("Layout is nested rows and columns. The window itself is a column with "
      "8 px of padding. `swan_row(ui, ...) { }` opens a row, runs the block "
      "once and closes it. Width, height, padding and gaps use Tailwind 4 units "
      "of 4 px each. Use `SWAN_W_PX(70)` for a width of 70 px.")
    program("layout", shots)
    h2("Sharing space")
    table([["Style", "Effect"],
           ["SWAN_FLEX_1", "Start from zero width and grow by 1, so siblings "
            "with FLEX_1 end up equal. This is what centres the time."],
           ["SWAN_GROW(n)", "Keep the natural size, then take a share of the "
            "spare room in proportion to n."],
           ["SWAN_W(n), SWAN_H(n)", "A fixed size."],
           ["SWAN_W_FULL, SWAN_H_FULL", "The parent's full width or height."],
           ["SWAN_P(n), SWAN_PX, SWAN_PY", "Padding: all sides, left and "
            "right, top and bottom."],
           ["SWAN_GAP(n)", "Space between children. The default is 2 (8 px)."]],
          [160, 310])
    p("A container only has spare room to hand out if it is bigger than its "
      "contents, so give it a size, `SWAN_W_FULL` or `SWAN_GROW`.")
    p("For a scrolling list, give a column `SWAN_OVERFLOW_Y_AUTO` and "
      "a height, or use `SWAN_FLEX_1` to take the space left in a window "
      "with a set height. Keep fixed controls outside that column.")
    h2("Alignment")
    p("`SWAN_JUSTIFY_START`, `_CENTER`, `_END` and `_BETWEEN` work **along** "
      "the direction: left to right in a row. `SWAN_ITEMS_START`, `_CENTER`, "
      "`_END` and `_STRETCH` work **across** it.",
      "The default is stretch, as in Tailwind. In a row, a label is as tall "
      "as the row with its text at the top; in a column, a button is as wide "
      "as the column. Add `SWAN_ITEMS_CENTER` to rows that mix labels, "
      "buttons and icons. Bars, graphs and custom spaces keep their size.")
    h2("Leaving a block early")
    p("The block is a `for` loop that runs once. `return`, `break` or `goto` "
      "inside it would skip the close, so close the container first. swan "
      "stops with a message if one is left open.")
    code("""
swan_row(ui) {
        if (!data) {
                swan_row_end(ui);
                return;
        }
        swan_label(ui, data->name);
}
""")
    h2("Try it")
    p("Replace both `SWAN_FLEX_1` with `SWAN_GROW(1)` and watch the time "
      "move off centre. Run with `SWAN_DEBUG=layout` to print the tree on "
      "each frame.")

    chapter("5. Colour and themes")
    p("Name a **role**, not a colour. `SWAN_BG(SWAN_PRIMARY)` follows "
      "whatever theme is active, and text on that background uses the "
      "matching content colour automatically.")
    program("themes", shots)
    table([["Role", "Use it for"],
           ["SWAN_BASE_100, 200, 300", "The window, raised cards, and wells "
            "or borders."],
           ["SWAN_PRIMARY, SECONDARY, ACCENT, NEUTRAL", "Emphasis, from "
            "strongest to plain."],
           ["SWAN_INFO, SUCCESS, WARNING, ERROR", "Status."],
           ["SWAN_MUTED", "Secondary text, with SWAN_TEXT(SWAN_MUTED)."]],
          [190, 280])
    p("Built-in themes: `dark` (the default), `light`, `nord`, `dracula`, "
      "`catppuccin`, `latte`, `gruvbox`, `solarized`, `tokyo-night`, "
      "`rose-pine`, `everforest` and `synthwave`.",
      "Choose one with `app.theme`, or switch while running with "
      "`swan_set_theme`, which applies from the next frame. The "
      "`SWAN_THEME` environment variable overrides the app's choice at "
      "startup:")
    code("SWAN_THEME=gruvbox swan run themes.c")
    p("Prev and Next start from the active theme. Look up "
      "`swan_theme_name(ui)` in the list returned by `swan_theme_at` so "
      "the buttons also work when you choose a different startup theme.")
    p("For your own colours, point `app.custom_theme` at a "
      "`struct swan_theme`: a name, one `0xAARRGGBB` value for each role, "
      "and a button corner radius. `SWAN_BG_RGB` and `SWAN_TEXT_RGB` take a "
      "fixed `0xRRGGBB` for the rare colour that shouldn't follow the theme.")
    h2("Try it")
    p("Run the earlier chapters in `light`. Anything that looks wrong is "
      "probably a hard-coded colour.")

    chapter("6. Widgets and components")
    p("Besides labels, buttons, text fields and progress bars, swan ships three "
      "components. Apps that don't call one don't link it.")
    program("widgets", shots)
    table([["Call", "Input"],
           ["swan_battery(ui, percent, charging)", "0 to 100. Green when "
            "charging, warning below 30%, error below 15%."],
           ["swan_graph(ui, values, count, ...)", "Values from 0 to 100, "
            "oldest first."],
           ["swan_waveform(ui, samples, count, ...)", "Samples from -1 to 1. "
            "Add SWAN_DOTTED, SWAN_FILLED or both."]],
          [220, 250])
    p("Graphs and waveforms are 160 x 48 unless you size them. swan copies "
      "the data while `draw` runs, so the array may be a local.")
    h2("Try it")
    p("Put each graph in its own card: a column with `SWAN_P(2)`, "
      "`SWAN_BG(SWAN_BASE_200)` and `SWAN_ROUNDED_LG`, with a small muted "
      "title above the graph.")

    h2("Text fields")
    p("Put a zero-initialised `char query[80]` in your state. "
      "`swan_input(ui, s->query, sizeof s->query)` returns true when you "
      "edit it. Check `swan_input_submitted(ui)` immediately afterwards "
      "for Enter. Click or Tab to focus, and press Escape to leave the field. "
      "The search example uses `SWAN_AUTOFOCUS` so you can type immediately.")

    h2("Button identity (optional)")
    p("Swan recognises each button by "
      "its source file and line within its enclosing rows, columns and keys.",
      "Repeated calls at one site count in order. If a list can change, wrap "
      "each item in `swan_key(ui, items[i].id) { ... }`. Use a stable integer "
      "unique within the parent. The array index changes when items move.")

    chapter("7. Reading the system")
    p("On Linux much of what a panel shows is a text file under `/proc` or "
      "`/sys`. This one reads `/proc/meminfo` once a second and keeps a "
      "minute of history.")
    program("meter", shots)
    p("The screenshot polls 60 times in quick succession, so its history is "
      "flat. On your machine it starts empty and fills over a minute.")
    h2("Patterns worth copying")
    bullets("Format text in `poll`, where the numbers change, and let `draw` "
            "just show it.",
            "Check every read. If the file is missing, return false and keep "
            "what you had.",
            "Keep history as a fixed array and `memmove` it along. There is "
            "nothing to allocate or free.",
            "Pause is a flag that `poll` checks.")
    p("To use a system library, name its pkg-config package in a comment and "
      "the `swan` command adds the flags:")
    code("/* swan-pkg: libpulse-simple */")
    h2("Try it")
    p("Add CPU use. `examples/monitor.c` in the checkout uses "
      "`swansys_read_cpu` from `swan-system.h`. Compare yours with it afterwards.")

    chapter("8. Drawing your own components")
    p("When no widget fits, draw one. There are two ways, depending on "
      "whether the size is known in advance.")
    program("pill", shots)
    h2("Fixed size: swan_space")
    p("`swan_space` claims a spot in the layout and returns "
      "`{ 0, 0, w, h }`. Until the next widget or container, `swan_fill`, "
      "`swan_text` and the clip calls are relative to its top left, in "
      "logical pixels.")
    bullets("`swan_fill(ui, rect, radius, argb)` draws a rectangle. A radius "
            "of half the height makes a pill.",
            "`swan_clip_begin` and `swan_clip_end` keep drawing inside a "
            "rounded shape. Clips don't nest.",
            "`swan_color` turns a theme role into the ARGB value these calls "
            "need.")
    h2("Final size: swan_custom")
    p("`swan_custom` takes a paint callback that runs after layout, when the "
      "size is known. Its canvas is in **physical** pixels, so a 1 px line "
      "stays one pixel at any scale. Draw only with `swan_canvas_fill`.",
      "swan copies `bytes` of `data` straight away. Pointers inside that "
      "data are not followed. A callback may run several times or not at "
      "all, so it must only paint.",
      "`canvas->color` comes from `SWAN_BG` (primary by default) and "
      "`canvas->content` is the surrounding text colour.")
    h2("Try it")
    p("Make the pill turn `SWAN_ERROR` below 20%. Then look at "
      "`components/battery.c` and `components/graph.c`: the shipped "
      "components use exactly these calls.")

    chapter("9. Keeping redraws cheap")
    p("By default swan repaints the whole window on each frame. For a panel "
      "that redraws often, give a row or column a version number with "
      "`SWAN_CACHE`. While the number stays the same, its pixels are reused.")
    program("cache", shots)
    bullets("Bump the version whenever the contents change. Use a counter "
            "that only moves forward, not a one-frame dirty flag: each "
            "Wayland buffer can hold a different older version.",
            "`draw`, layout and click handling still run every frame. Only "
            "painting is skipped.",
            "Painting in a cached container is clipped to its bounds, so "
            "leave room for text and custom drawings.",
            "Nested versions work independently, but a new outer version "
            "repaints everything inside.")
    p("Add caching only when you have a reason to. A forgotten version bump "
      "leaves stale pixels on screen. Note that the Raise button is as wide "
      "as the column: that's the stretch default from chapter 4.")
    h2("Try it")
    p("Delete `c->level_version++` and click Raise a few times. Watch which "
      "parts update, then put the line back.")

    chapter("10. Putting it together")
    p("The last app is a panel with system load, a centred clock and the "
      "battery. It needs nothing new: state and `poll` (chapter 2), flexible "
      "sides (chapter 4), theme roles (chapter 5) and components "
      "(chapter 6).")
    program("panel", shots)
    p("Build optimised binaries for everyday use. On our Linux build, the shipped examples "
      "took 104 to 112 KiB each on disk.")
    code("""
swan build panel         # ./panel, optimised and stripped
swan install panel       # into ~/.local/bin
""")
    p("To start it with Hyprland, add `exec-once = panel` to your config.")
    h2("Ideas for your own")
    bullets("A focus timer with start, stop and a progress bar.",
            "A row of theme buttons built with `swan_theme_at`.",
            "A disk usage card for each mount, using `statvfs`.")

    chapter("When something goes wrong")
    table([["Symptom", "Likely cause"],
           ["The window is the wrong size", "The compositor is tiling it. "
            "Add a float rule."],
           ["The app exits at once", "Read the message. Common ones: poll "
            "without poll_ms, or an unknown theme name."],
           ["Text sits at the top of a row", "Items stretch by default. Add "
            "SWAN_ITEMS_CENTER."],
           ["GROW or SPACER does nothing", "The container has no spare room. "
            "Give it W_FULL, a size or GROW."],
           ["A click is ignored or hits the wrong button", "Check for repeated "
            "calls that need a stable swan_key (chapter 3)."],
           ["The screen doesn't update", "poll returned false, or a "
            "SWAN_CACHE version wasn't bumped."],
           ["A compile error on a style", "Only SWAN_* values are styles."]],
          [190, 280], mono_first=False)
    h2("Debugging tools")
    bullets("`SWAN_DEBUG=1 swan run NAME.c` logs each frame and its cause.",
            "`SWAN_DEBUG=layout` prints the layout tree.",
            "`swan run` builds with AddressSanitizer and UBSan; "
            "`--no-sanitize` turns them off.",
            "`swan doctor` checks your setup.")
    h2("Not there yet")
    p("No multiline editor. No layer-shell, so no "
      "anchoring to a screen edge. Wayland only. No accessibility support. "
      "See `swan-plan.md` for the project roadmap.")

    chapter("Quick reference")
    table([["Call", "What it does"],
           ["swan_input, swan_input_submitted", "Edit a line and check for Enter."],
           ["swan_run(&app)", "Open the window and run."],
           ["swan_row, swan_col", "Containers, used as blocks."],
           ["swan_row_end, swan_col_end", "Close early."],
           ["swan_spacer", "Take the spare room."],
           ["swan_label, swan_button, swan_progress", "Core widgets."],
           ["swan_battery, swan_graph, swan_waveform", "Components."],
           ["swan_space, swan_custom", "Claim space for your own drawing."],
           ["swan_fill, swan_text", "Draw in logical pixels."],
           ["swan_clip_begin, swan_clip_end", "Clip to a rounded rectangle."],
           ["swan_canvas_fill", "Draw inside a paint callback."],
           ["swan_text_width, swan_text_height", "Measure default-size text."],
           ["swan_color", "A theme role as ARGB."],
           ["swan_set_theme, swan_theme_name, swan_theme_at", "Themes."]],
          [240, 230])
    table([["Styles (all start SWAN_)", "Group"],
           ["W H W_FULL H_FULL", "Size"],
           ["P PX PY GAP", "Space"],
           ["GROW FLEX_1", "Flex"],
           ["JUSTIFY_* ITEMS_* CENTER", "Alignment"],
           ["BG TEXT BG_RGB TEXT_RGB", "Colour"],
           ["ROUNDED ROUNDED_FULL", "Shape"],
           ["FONT_BOLD TEXT_XS through TEXT_2XL", "Text"],
           ["TEXT_LEFT TEXT_CENTER TEXT_RIGHT", "Text position"],
           ["SM LG OUTLINE GHOST", "Buttons and bars"],
           ["DOTTED FILLED", "Waveforms"],
           ["CACHE", "Repainting"]], [240, 230])
    p("When a style is given twice, the last one wins. `include/swan.h` is "
      "the full reference and every call is documented there.")


def main():
    with tempfile.TemporaryDirectory() as tmp:
        shots = Path(tmp)
        render(shots)
        write(shots)
        doc = Doc(str(OUT), pagesize=A4, title="Learning swan")
        frame = Frame(62, 52, A4[0] - 124, A4[1] - 104, 0, 0, 0, 0)
        doc.addPageTemplates(PageTemplate(frames=[frame], onPage=footer))
        doc.multiBuild(story)
    print(f"wrote {OUT.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
