// The Swan book. Build it with
//   make book
// book-style.typ has its look, and says what step, after, shot and the others do.
#import "book-style.typ": *
#show: book

= Introduction

Swan is a C11 library for small Wayland apps and desktop panels. A single C file
is enough for a todo app (the world needs one more!), a focus timer or a process
monitor that works exactly the way you want it to.

Swan has built-in layout and theming systems so it is easy to make a nice
looking app without much effort.

#heading(level: 2, numbering: none)[What makes Swan different]

- *No toolkit runtime.* An app is one small executable, with no scripting engine
  and no event-loop framework to carry around.
- *Layout like Tailwind, color like DaisyUI.* One container, `sw_div`, with
  styles you may already know: `flex-row` is `sw_s.flex_row` and `p-2` is
  `sw_s.p(2)`. Colors are theme _roles_ such as `sw_c.primary`, never hex
  codes. Change the theme and the whole app follows.
- *Immediate mode.* You do not build widgets and wire up callbacks. You write a
  function that draws the current state, and swan calls it again whenever something changes.
- *Frugal.* Buffers are reused, only changed regions are repainted, and parts of a
  window can be cached entirely if needed.
- *Shaders when you want them.* A few lines are enough to draw with the GPU, in the
  colors of your theme. Apps without a shader don't contain any of it.

= Getting started

== What you need

#lead[Swan only works with Linux / Wayland, so you will need a machine running that.
Building apps needs a C compiler, pkg-config and a few packages for Wayland development. Finished apps need nothing extra installed on modern Wayland desktops and can be distributed as a single file.
The easiest way to get going is to install the Swan CLI (shown below). Building
from source is also straightforward and described in the README.md on the GitHub landing page.]

```console
curl -fsSL https://osigurdson.github.io/swan/install.sh | sh
```

Swan itself comes compiled, so only your own apps are compiled on your computer.

#lead[Then run swan doctor as shown below. If anything is missing, swan doctor will let you know and provide you with the pacman / apt command to install what's needed. Run swan doctor again to verify. Note that more advanced apps using shaders require a few additional dev dependencies - Swan lists these as well.]

```console
$ swan doctor
Building apps:
  [x] C compiler: cc...
  [x] pkg-config
  ...

Everything Swan needs is installed. Happy Swaning!
```

== The swan command

#lead[Use the swan command to create and run a project as shown below. This creates a
new swan project in a helloswan folder with a starter helloswan.c file. Build and run
the starter app as shown below. It will run on any modern Linux Wayland desktop. See Appendix~#num(<app:needs>) for details.]

```console
$ swan init helloswan
$ cd helloswan
$ swan build helloswan.c
$ ./helloswan
```

#shot("hello", 720)[`helloswan.c` running in its window]

That's it! You've built your first Swan app. It's a single binary that you can copy to (nearly) any Wayland machine and run - you do not need Swan to run it. Close it and we will dig into the
code in the next section.

= Hello, Swan!

#lead[Okay, let's have a look at our app from the last section. Open helloswan.c in a
text editor.]

```c
#include "swan.h"
#include <stdio.h>

static void draw(sw_ui *ui, void *data) {
    (void)data;
    int *clicks = sw_state(ui, int);
    char btn_text[32];

    snprintf(btn_text, sizeof btn_text, "Clicked %d", *clicks);
    sw_div(ui, sw_s.items.center) {
        sw_label(ui, "Hello, Swan!");
        if (sw_btn(ui, btn_text)) {
            *clicks += 1;
        }
    }
}

int main(void) {
    sw_app app = {
        .width = 240,
        .height = 160,
        .draw = draw,
    };

    return sw_run(&app);
}
```

#lead[First of all, let's look at the state. In this case, it is a single number: how many clicks the button
received.]

```c
    int *clicks = sw_state(ui, int);
```

`sw_state` gives you a place to keep an `int`, which starts at zero. You get a pointer to it, so read and change the
number with `*clicks`. If you know React, this is like `useState`, and it is used primarily to manage UI state. More on
state in Section~#num(<sec:state>).

The `data` argument in `draw` is used to manage application state (more on this in
Chapter~#num(<chap:interacting>)). We don't need it yet, and `(void)data;` tells the compiler so.

Swan calls the draw function when the application needs to be re-drawn. This can
happen on keyboard / mouse events and also when the app receives new data using
a timer or another event (more on those later!).

Finally, we lay out the label and button using a `sw_div`. If you've used HTML and Tailwind
this should be familiar. If not, know that a div is a box that holds other things, and that it stacks
them from top to bottom unless you say otherwise. Here we get a label "Hello, Swan!" stacked on top
of a button which displays the number of times it has been clicked.

#lead[Everything after `ui` is a style. There is just one here: `sw_s.items.center` centers the
children from side to side. All styles live in `sw_s`, so type `sw_s.` in an editor with
completion to see them. More on layout in Chapter~#num(<chap:layout>).]

```c
    sw_div(ui, sw_s.items.center) {
        sw_label(ui, "Hello, Swan!");
        if (sw_btn(ui, btn_text)) {
            *clicks += 1;
        }
    }
```

#heading(level: 2, numbering: none)[Let's make a change]

#lead[The swan CLI can run your app and watch for any changes. This makes tweaking
your UIs very simple as you can see the changes immediately upon saving the
file.]

```console
$ swan run helloswan.c --watch
```

Leave it running, with helloswan.c open in your editor beside it. We will make four small edits to
the `draw` function, one line at a time. The line to edit is highlighted.

#heading(level: 3, numbering: none)[1\. Change the text]

#lead[Give the label a new message and save the file. The window updates right away.]

#edit("tutorial/src/hello-edit.c", 10, 15, 11, 720, "hello-edit")

#heading(level: 3, numbering: none)[2\. Everybody move to the left]

#lead[Change `center` to `start` and save. The label and the button move to the left (more on
layout in the next chapter).]

#edit("tutorial/src/hello-start.c", 10, 15, 10, 720, "hello-start")

#heading(level: 3, numbering: none)[3\. Everybody move to the right]

#lead[You know what to do. Change `start` to `end` and save.]

#edit("tutorial/src/hello-end.c", 10, 15, 10, 720, "hello-end")

#heading(level: 3, numbering: none)[4\. Dealing with errors]

This is mostly for other people, as you probably don't make any typos. But, if you do, watch mode will highlight them in the UI you are working in so you don't have to go looking for them.

#lead[To see this for yourself, break the app on purpose. Add the highlighted line, which tries to store
text in a number, and save.]

#edit("tutorial/hello-error.c", 10, 16, 12, 720, "hello-error")

The message starts with the place to look, line 12 of helloswan.c, and then says what is wrong. The
last version that worked is still there behind it. Delete the line and save again, and the message
goes away.

When you build something you'd like to keep, `swan install add` puts it in your app menu, next to your other apps. We'll hold off for now, as few people need a counter that badly. More on this in Chapter~#num(<chap:install>).

= Layout Basics <chap:layout>

Layout is built from one container, `sw_div`. This chapter goes through what it can do, one
small piece at a time. Each piece shows the code on the left and the window it draws on the right,
and the highlighted line is the one to look at.

Every piece is the inside of a `draw` function. To try one, keep helloswan.c running in watch
mode, replace what is between the braces of `draw`, and save. Here is the first:

#step("block")

A div is written as a block. Everything inside the braces is a child of that div, and a div stacks its
children from top to bottom.

The names of the styles come from Tailwind, a popular way to style web pages. If you know it, you know most of them
already, and Section~#num(<sec:tailwind>) shows the two side by side. If you don't, just read on. The full list is in
Appendix~#num(<app:layout>).

== Stacking and gaps

A div stacks its children and puts 8 px of space between them. Here are three buttons:

#step("stack")

Without `sw_s.items.start`, each button would stretch to the full width.

Add `sw_s.flex_row` and they go side by side instead:

#step("stack-row", 2)

`sw_s.gap(n)` changes the space between them. With no gap, the buttons touch:

#step("stack-gap-0", 2)

Sizes in Swan count in units of 4 px, as in Tailwind. That is about a millimeter on most screens, and it follows
your desktop's scale. So a gap of 4 is 16 px:

#step("stack-gap-4", 2)

== Padding and boxes

#lead[So far the divs have been invisible. Give one a background and it becomes a box.
`bg.base_200` is a shade lighter than the window. More on color in the next chapter.]

#step("box", 2)

The text is tight against the edge. Padding is space inside the box, around its contents, and
`sw_s.p(n)` adds it on all four sides:

#step("box-p", 2)

Use `px` for just the left and right, and `py` for just the top and bottom:

#step("box-px", 2, 3)

`sw_s.rounded.xl` rounds the corners:

#step("box-rounded", 3)

`rounded_l`, `rounded_r`, `rounded_t` and `rounded_b` round only the left, right,
top or bottom. That way boxes that touch can look like one, with round ends:

#step("box-rounded-side", 3)

A box is as wide as the space it is in. `sw_s.w(n)` gives it a width of its own, and `sw_s.h(n)` a height:

#step("box-w", 3)

That is 30 units of 4 px, so 120 px. To give a size in pixels instead, add `_px`: `sw_s.w_px(120)` is the same
width.

== Stretching and lining up

Children stretch to fill the space across the div. In a row, that means they are as tall as the row.
This one is 64 px tall, so the button is too. The label's text stays at the top:

#step("stretch")

That is rarely what you want. `sw_s.items.center` keeps the children at their own height and
lines them up in the middle:

#step("stretch-center", 4)

Most rows in this book use it.

== Sharing the room

Children are only as wide as they need to be, which often leaves some room at the end of a row:

#step("grow-none")

`sw_s.grow(1)` lets a child take that spare room:

#step("grow-one", 6)

When several children grow, they share it. The number is the size of each share, so here Two gets
twice as much of the spare room as One:

#step("grow-two", 4, 6)

Growing starts from the size of the text. Two labels with the same share still end up with different
widths if one has more to say:

#step("grow-uneven", 4, 6)

To make them match, use `sw_s.flex_1`. It shares out the whole row, not just what is left over:

#step("grow-flex-1", 4, 6)

A `flex_1` box is never smaller than its contents. When an equal share is too small for one, it
takes what it needs and the others share the rest.

== Text that doesn't fit

A label that is too long for its window goes on to the next line:

#step("long")

Lines break at a space or after a hyphen, never inside a word. To start a new line yourself, put
`\n` in the text.

That is what you want for a message, but not in a list, where every row should be one line:

#step("long-row")

Add `sw_s.truncate` and the label stays on one line, and gives up some width. It ends with an
ellipsis:

#step("long-truncate", 4)

A short name has the opposite problem. The size comes right after it, so in a list of files the sizes
wouldn't line up:

#step("long-short", 3)

`sw_s.flex_1` fixes that, by giving the name all the spare room:

#step("long-flex-1", 4)

It goes on the label, not the row, because the label is what should grow. The row is already as wide
as the window.

Now put it together. Every file needs the same row, so the row goes in a function of its own:

#listing("tutorial/src/layout-truncate.c", lines: (4, 16), "layout-truncate")

#shot("layout-truncate", 720, scale: 0.3)[`layout-truncate.c`: the second name is cut, and the sizes line up]

A number shouldn't be cut, as nobody could tell what is missing. For the one large number on a clock or a
calculator, use `sw_s.text.fit` instead. It makes the text smaller until it fits, and keeps the label as
tall as it was, so nothing around it moves.

As an aside, notice that `file` is an ordinary C function that draws one row, and `draw` calls
it once for each file. This is how you build reusable components in Swan: write a function that takes
`ui` and whatever it needs to show, and call it wherever you want one.

== Not too narrow, not too wide <sec:limits>

Sometimes a fixed width is too strict. These two numbers have different lengths, so the names after them
don't line up:

#step("limit-none")

`sw_s.min_w(n)` gives a label at least that much room. Now a number can go from 7% to 100% and
nothing beside it moves, and one that is longer still gets the room it needs:

#step("limit-min", 2)

This is also the first `SW_STYLE`. It puts one or more styles in a variable, so that both numbers can use the same ones.
More on that in Section~#num(<sec:bundles>).

`sw_s.max_w(n)` is the other way around. The label is as wide as its text, but never wider than
this. With `truncate`, a long title is cut there, although the window has room for more:

#step("limit-max", 4)

Both work on divs too. A child that grows stops at its `max_w`, and its siblings share the room it
couldn't use. If the two contradict each other, `min_w` wins. As with `w`, there are
`min_w_px` and `max_w_px` for pixels.

`min_h` and `max_h` do the same for the height. A list with `max_h` and
`overflow_y_auto` is as tall as what is in it, up to where it starts to scroll.

== Pushing things apart

Children start at the left of a row. `sw_s.justify` puts them somewhere else, such as the middle:

#step("justify-center", 2)

Or the end:

#step("justify-end", 2)

`between` spreads them out, with the first and last at the edges:

#step("justify-between", 2)

For more control, use `sw_spacer(ui)`. It is an empty child that takes all the spare room, so it
pushes everything after it to the far end:

#step("justify-spacer", 5)

== A truly centered middle

Panels often have something on the left, a clock in the middle, and something on the right. Two spacers
look like the way to do it:

#step("middle-off")

But the clock isn't in the middle. The spacers are the same width and the labels beside them are not,
so the longer label pushes the clock to the right. Give both outer labels `sw_s.flex_1`
instead, so that they are the same width. Then what is between them has to be in the middle:

#step("middle", 3, 5)

`sw_s.text.right` puts the text at the right of its label. The same idea works when the outer
parts are divs with several things in them. Here is a real panel:

#listing("tutorial/src/layout.c", lines: (7, 22), "layout")

#shot("layout", 1320)[`layout.c`: the clock stays centered]

== Grids

`sw_s.grid_cols(n)` puts children in `n` equal columns, and starts a new line when one is
full. The children here come from a loop, which is just ordinary C:

#step("grid-3", 5)

Change the number and the same children fall into two columns:

#step("grid-2", 5)

Items on a line share the height of the tallest. A grid suits tiles, swatches and calendars, where
every box should match. If the grid itself is taller than it needs to be, its lines share the rest, so a grid
of buttons with `sw_s.grow(1)` fills the window.

A child can also take more than one place, like the tall = and the wide 0 on a calculator:

#step("grid-span", 5, 6)

There are three columns. 1, 2 and = fill the first line, and `sw_s.row_span(2)` makes = reach down into the second. That
leaves two places there, and 0 takes both with `sw_s.col_span(2)`.

When the children have different widths, such as a set of tags, use a row with `sw_s.flex_wrap`. What
doesn't fit goes on to another line, as words do.

== Reusing styles <sec:bundles>

When several boxes should look alike, the styles get repetitive:

#step("card-repeat")

Name the look once with `SW_STYLE`, and use the name as you would any other style. The window
looks exactly the same:

#step("card", 7, 8)

When a style is given twice the last one wins, so what comes after `card` adjusts it. Here the
second card takes everything from `card` except its background:

#step("card-override", 8)

A named style lasts until the end of the block it is written in, like any local variable. Make it in the
function that uses it, and don't return one. For a look shared by a whole file, write a function that
draws the card, or a macro that lists the styles:

```c
#define CARD sw_s.p(2), sw_s.bg.base_200, sw_s.rounded.lg
```

== Scrolling

Say that you have twenty messages, and room for only a few. `sw_s.max_h(n)` makes a div as tall as what is in it, but no
taller than this:

#step("scroll-spill", 4)

That may not be what you expected. The blue box did stop at its limit, but the messages that don't fit are still drawn,
past its end. This is how CSS works too: `max-height` sets the size of the box, and `overflow` says what happens to the
rest. (`text.base_content` keeps the text light, so that you can see it outside the box.)

Add `sw_s.overflow_y_auto`, and the div scrolls instead:

#step("scroll-max", 4)

Now the wheel, the touchpad and the scroll bar all work.

Often a list should fill the window, whatever its size. Then use `sw_s.flex_1` in place of `max_h`, and the div takes the
height that is left:

#step("scroll", 3)

The title is outside the scrolling div, so it stays put while the messages move.

== One thing over another <sec:layers>

So far every child has had a place of its own. `sw_s.absolute` takes one out of the line and lays it
over its div instead. The others are laid out as if it weren't there. `top`, `right`,
`bottom` and `left` say how far it is from those edges:

#step("over-corner", 7, 8)

In Tailwind the card would need `relative` too. In Swan the edges are always those of the div
around it.

`sw_s.inset(n)` sets all four at once, so `inset(0)` covers the div from edge to edge. That
gives you a second layer, with a layout of its own. `sw_s.bg_opacity(60)` makes a background 60%
solid, so that what is behind shows through. The text on it stays solid:

#step("over-glass", 6, 11)

Things are drawn in the order they are written, so put what goes on top last. Empty parts of a layer
let clicks through to what is below, but a background, a button or a drawing doesn't.

== Fitting the window <sec:responsive>

When someone resizes your app's window, one layout doesn't always suit every size. Two boxes that look
good side by side in a wide window get squashed in a narrow one. A UI that changes its layout to suit
the window is called _responsive_.

Tailwind does this with prefixes: `sm:flex-row` means "a row, once the window is at least
640 px wide". In Swan it is a function. `sw_sm(ui)` is true from that same width, so you can
use it to choose between a row and a stack. In a narrow window, the boxes stack:

#step("window", 2, 3)

In a wide one, the same code puts them side by side:

#gallery(columns: 1, 262pt, ("step-window-2",))

There are four of these. `sw_sm`, `sw_md` and `sw_lg` are for windows at least 640,
768 and 1024 px wide, the same as in Tailwind. `sw_xs`, at 480 px, is Swan's own, for small
panels. As in Tailwind, start with the narrow layout and say what changes as it gets wider:
`sw_sm(ui)` means "from 640 px up", not "small windows".

They return a plain `bool`, so they work anywhere C takes one. This grid has four columns in a
wide window and two in a narrow one:

```c
sw_div(ui, sw_s.grid_cols(sw_md(ui) ? 4 : 2)) {
```

For the height, compare `sw_window_rect(ui).h` with what your layout needs. Tailwind has no names for
heights either.

A component may not know where it will be used: the same card can be in a wide column or a narrow one.
`sw_div_rect(ui)` is the room inside the div around the call, like Tailwind's `@container`:

```c
sw_div(ui, sw_s.w_full) {
    bool wide = sw_div_rect(ui).w >= 384;
    sw_div(ui, wide ? sw_s.flex_row : sw_s.flex_col) { ... }
}
```

Swan only knows the size of a div once everything is laid out, so this is the size in the last frame. When it
changes, Swan draws again before anything is shown.

`showcase/dashboard.c` puts these pieces together in a larger app.

Some windows are too small for any version of the normal layout. `sw_tiny(ui)` is true under
256 px wide or 180 px tall. It isn't in Tailwind. It is Swan's own, because a desktop window can be
made far smaller than a web page usually is. GNOME's libadwaita has something similar: you can write a
breakpoint for a small width or height, but you choose the sizes yourself.

Check it first, draw the one thing that matters, and return. A weather app might show just the
temperature, large and in the middle. `h_full` makes the div as tall as the window, so that
`justify.center` has room to center it from top to bottom:

#step("window-tiny", 2)

You don't have to resize a window to check all this. `swan agent shot` takes a picture at any size, and warns
about what doesn't fit, with the line that drew it:

```console
$ swan agent shot weather --size 300x200
swan: weather.c:31: "Tomorrow" is 24 px past the right of the window
```

It can also use the app first. `--type`, `--key`, `--click` and `--hover` are done in
the order you give them:

```console
$ swan agent shot search --type cal --key enter --click Calgary
```

Two more commands need no eyes. `swan agent inspect` lists what is shown, and `swan agent check` fails if
something isn't as you say, or doesn't fit. In front of a text you can say what it has to be, here a button and then
a label:

```console
$ swan agent inspect search --type cal
$ swan agent check search --type cal --expect button:Calgary --key enter --expect label:Calgary
```

A click finds the first button or other control with that text, or give it a place in the window, such as
`40,120`.

== The window is a div too <sec:windowstyle>

All this time, something has kept your widgets away from the edges of the window. The window is itself a
div, with 8 px of padding. That suits most apps.

It doesn't suit a bar. Swan apps can also be _docked_: attached to a side of the screen, like the bar at the top of many
desktops that shows the time and the battery. Chapter~#num(<chap:docks>) shows how to make one. A bar should reach the
edges, and here the padding keeps it from them:

#step("window-bar")

Swan opens this div for you, so its styles go in `main`, next to the name and the size:

```c
sw_app app = {
    .name = "bar",
    .style = sw_s.p(0),
    .draw = draw,
};
```

#after("window-bar-2")[
  The same `draw` now fills the window, from edge to edge.
]

For more than one style, use `SW_STYLE(sw_s.p(0), sw_s.gap(0))`. The window takes padding, a gap,
`flex_row`, `justify`, `items`, `bg` and `text`. Its size is still
`.width` and `.height`.

That is the size to start with. A tiling compositor, such as Hyprland or Sway, decides for itself, and may
give a small calculator the whole screen, with keys the size of postcards. Say how large the app can
usefully be, and it stays in the middle of the wallpaper:

```c
sw_app app = {
    .width = 320,
    .height = 460,
    .max_width = 480,
    .max_height = 720,
    .draw = draw,
};
```

= Color and themes

In Swan you usually don't pick a color, such as blue. You say what the color is _for_, and the
theme decides how it looks. These jobs are called _roles_, and the names come from DaisyUI, a popular
add-on for Tailwind. As in the last chapter, you can paste each piece into `draw` and watch it
change.

== The main action

Two buttons with no color look equally important:

#step("color-none")

`primary` is the role for the main thing to do in a window. Now it is clear which button to press:

#step("color-primary", 3)

The code never says "blue". That came from the theme, so change the theme. This line goes in
`main`, and `draw` stays exactly as it was:

#step("color-theme", 3, picture: "color-primary-2")

Save is still the main action, but now it is hot pink, and the rest of the window changed to match.
Take the line out again if you want your window to look like the pictures that follow.

Buttons take `sw_s.primary` directly. Everywhere else, say which part to color: `sw_s.bg`
for the background or `sw_s.text` for the text.

== Backgrounds

There are three shades for backgrounds. The window itself is `base_100`. Put a card on it with
`base_200`:

#step("color-card", 2)

`base_300` is one step further, for something inside the card:

#step("color-well", 6)

== Text you can always read

Give the same card a `primary` background, and look at the text:

#step("color-content", 2)

It turned dark, and you didn't ask for that. Every background role comes with a text color that is
readable on it, and Swan uses it for everything inside. It is a role too, called
`primary_content`, but you rarely need to write it yourself.

When text matters less, such as a hint or a date, use `muted` to make it stand back:

#step("color-muted", 6)

== Under the mouse <sec:hover>

Buttons light up when the mouse is on them. `sw_s.hover` does that for anything else. It holds the
colors to use while the mouse is there:

#step("color-hover", 6, with-next: true)

#after("color-hover-2")[
  With the mouse on Sent, its background is `primary`, and the text changed to match, just as
  it did in the last section.
]

There are two groups, `sw_s.hover.bg` and `sw_s.hover.text`, with the same roles as
`sw_s.bg` and `sw_s.text`. The mouse is also on a div when it is on something inside it. This
only changes how things look. To find out about a click, add `sw_s.pointer`, which
Appendix~#num(<app:controls>) explains. Buttons and other controls keep the hover look they have.

== Good news and bad news

#lead[Four roles tell people how things are going: `info`, `success`, `warning` and
`error`.]

#step("color-status")

Three more are there for variety: `secondary`, `accent` and `neutral`.

== Choosing a color in code

Sometimes the color depends on a value. `sw_c` holds the same roles as plain values, which you can
keep in a variable. Turn one into a style with `sw_s.text_color` or `sw_s.bg_color`:

#step("color-variable", 3, 4)

Here the disk is more than 90% full, so the text is red. A `sw_color` can also be an argument to
your own function, which is handy for components.

== Themes

Here is a small card that uses a few roles:

#step("theme-card")

Because it only names roles, it works in any theme. This is the same code six more times:

#gallery(
  108pt,
  ("step-theme-card-2", "nord"),
  ("step-theme-card-3", "gruvbox"),
  ("step-theme-card-4", "rose-pine"),
  ("step-theme-card-5", "synthwave"),
  ("step-theme-card-6", "latte"),
  ("step-theme-card-7", "flexoki-light"),
)

You choose your app's theme with `.theme`, as you did with the two buttons. People who use your app can choose their own without changing the code:

```console
$ SWAN_THEME=gruvbox ./helloswan
```

There are thirty built in:

/ Dark: dark (the default), nord, dracula, catppuccin, gruvbox, solarized, tokyo-night, rose-pine,
  everforest, synthwave, github-dark, one-dark, night-owl, ayu, kanagawa, nightfox, oxocarbon,
  matte-black, vantablack, vague, vesper, miasma, osaka-jade and flexoki.
/ Light: light, latte, github-light, flexoki-light, gruvbox-light and rose-pine-dawn.

== Switching themes while the app runs

`sw_next_theme` moves to the next theme in the list. `sw_theme_name` says which one is in
use, so it makes a good label for the button:

#step("theme-next", 3)

Click it and the whole window changes. With thirty themes, though, that is a lot of clicking. A list
is quicker. `sw_theme_at(i)` gives the name of
each theme in turn, and `NULL` after the last one, which ends the loop. `sw_set_theme`
switches to a theme by name:

#step("theme-list", 5, 6)

Now for some fun. Add `#include <string.h>` at the top of your file, paste this into `draw` and
make the window bigger. Click a name, or use Prev and Next to go through them all:

#raw(lines-of("tutorial/steps/theme-browser.c", 2, none), lang: "c", block: true)

`strcmp` compares two strings and gives 0 when they match, so `on` is true for the theme in use.
That one gets the `primary` color, and `sw_s.scroll_into_view` scrolls the list to it, as
`scrollIntoView` does in a browser. `h(68)` leaves room for seven names, and `sw_progress`
draws a bar.

#gallery(
  columns: 2,
  186pt,
  ("step-theme-browser",),
  ("step-theme-browser-2",),
  ("step-theme-browser-3",),
  ("step-theme-browser-4",),
)

== Using the desktop's theme <sec:desktop-theme>

People often want all of their apps to match. For that, do nothing: an app without `.theme` uses the
desktop's theme, and changes with it while it runs. So leave `.theme` out, unless your app only looks
right in one theme.

If the desktop is #link("https://omarchy.org")[Omarchy], that is all there is to it. Your app has Omarchy's
theme already, and switching it changes your app too.

On any desktop, you can choose a theme for Swan apps with `swan-themes`. It is a Swan app itself, in the
showcase in Swan's source. Install it from there:

```console
$ cd showcase
$ ../cli/swan install add swan-themes
$ swan-themes
```

#gallery(columns: 1, 320pt, ("swan-themes",))

Move with the arrow keys, or type part of a name. The window shows each theme as you get to it. Press Enter,
and every running app that follows the desktop changes. It works from a terminal or a script as well:

```console
$ swan-themes list
$ swan-themes set nord
$ swan-themes current
```

You can choose two themes, a light one and a dark one, of any family. A theme you use becomes the one of its
kind, and `toggle` goes between them:

```console
$ swan-themes set nord
$ swan-themes set gruvbox-light
$ swan-themes toggle
```

That ends with nord. GTK apps, browsers and web pages turn light or dark along with Swan's, if the desktop
has `gsettings`. The *Light* and *Dark* switch in the window does the same, and `swan-themes light` and
`swan-themes dark` choose one of them. Until you have chosen both, Swan fills in the other: gruvbox for
gruvbox-light, for example.

When several themes are set, the first of these wins:

+ `SWAN_THEME`, for one run of one app
+ the app's own `.theme` or `.custom_theme`
+ the theme chosen with `swan-themes`
+ Omarchy's theme
+ `dark`

So after `swan-themes set`, Swan apps stop following Omarchy, while the rest of the desktop stays with it.
Until then `light`, `dark` and `toggle` do nothing there: switch the theme in Omarchy. To follow the desktop
again, give up your choice:

```console
$ swan-themes unset
```

An app that calls `sw_set_theme` or `sw_next_theme` has chosen for itself, and stops following
too, until it is started again.

=== Adding themes

Omarchy's themes work in `swan-themes` as they are. Put each one in a folder of its own in
`~/.config/swan/themes`. Swan reads only the `colors.toml` in it, so you can also
write a theme by hand. This is `~/.config/swan/themes/harbor/colors.toml`:

```txt
background = "#12212b"
foreground = "#d5e3ea"
accent = "#f2a65a"
red = "#e4572e"
green = "#7fb685"
yellow = "#f4d35e"
blue = "#5fa8d3"
magenta = "#c98bb9"
cyan = "#62b6b7"
```

Only `background` and `foreground` are required. Swan works out its roles from these: `accent`
becomes `primary`, `red` becomes `error`, and so on. It also picks the `_content` colors,
and adjusts any color that would be too hard to see, so it can differ a little from the file.

If you want to set a role yourself, put `swan_` before its name, as in
`swan_base_200 = "#1b2f3c"`. Swan uses that exactly as it is. `swan_radius = 0` makes the
corners square.

= Basic Controls <chap:interacting>

A control is something people can use, such as a button. This chapter goes through the ones a browser has
too: buttons, checkboxes, radio buttons, sliders, progress bars and text fields. They all work in the same way,
so once you know the button, you know most of it.

The examples have more to remember than one number, and most apps want to use such things in more than one place, or
save them. So they keep them in a struct of their own. Put it at the top of your file, and make one in `main`, where
`volume` gets a starting value. The rest start at zero:

```c
struct counter {
    int clicks;
    bool open;
    int size;
    int volume;
    char name[32];
    char note[200];
    int picked;
};

/* ...and in main: */
struct counter counter = { .volume = 40 };
sw_app app = {
    .width = 240,
    .height = 160,
    .state = &counter, /* passed to draw, as data */
    .draw = draw,
};
```

Swan hands `.state` to `draw` as `data`. It is a `void *`, as Swan doesn't know your struct, so `draw` starts by
giving it its type back: `struct counter *c = data;`. The `(void)data;` from before can go.

== Was it clicked?

`sw_btn` does two jobs. It draws the button, and it tells you whether the button was just clicked. So
you can read the `if` below as "draw this button, and if it was clicked, add one":

#step("act-click", 8, 9, with-next: true)

#after("act-click-2")[
  Click it, and the number goes up:
]

If you know HTML, notice what is missing. There is no `onclick`, and no code that updates the label.
Here is what happens instead:

+ You click, and Swan calls `draw`.
+ The label is drawn. It still says 0.
+ `sw_btn` returns true, just this once, so `clicks` becomes 1.
+ Swan knows a button was used, so it calls `draw` again straight away. This time
  `sw_btn` returns false, and the label says 1.

So you never have to change what is on the screen. Change your data, and `draw` shows it.

== How a button looks

A button comes in three sizes, and in two quieter versions, `sw_s.outline` and `sw_s.ghost`.
A ghost button is only text until the mouse is on it:

#step("act-looks")

For its color, say what it is for, such as `sw_s.primary` or `sw_s.error`, as in the last
chapter. The other controls take these sizes and colors too.

== Showing and hiding

The same idea makes things appear. The button flips `open`, and the label is only drawn when
`open` is true:

#step("act-open", 4, 5, with-next: true)

#after("act-open-2")[
  Click it, and the label appears. The text on the button depends on `open` too, but it is
  still the same button.
]

== State for one part of the window <sec:state>

Now make two of those. Each needs its own `open`, and with ten of them the struct fills up with things that the
rest of the app doesn't care about. `sw_state` keeps them out of it:

#step("act-state", 3)

Here Jasper was clicked and Banff wasn't. Each `place` has its own `open`, and there is nothing in the struct.

If you know React, this is `useState`. The difference is that you get a pointer, so there is no `setOpen`. Read
`*open` to see the value, and write to it to change it. Give `sw_state` any type you like, such as `int` or a
struct of your own. Call it as often as you need, anywhere in `draw`:

```c
bool *open = sw_state(ui, bool);
int *clicks = sw_state(ui, int);
```

It always starts at 0, which is `false` for a `bool`. When a part of the window isn't drawn any more, Swan
forgets its state, and it starts at 0 again if it comes back. So get the pointer each time, and don't keep it
for later.

So which one should you use? If you would want to save it, or show it somewhere else, it belongs in your own
struct. The volume does, and so does the town someone picked. Whether a section is open is for `sw_state`.

=== The rules

You can use `sw_state` for a long time without knowing these. They are for when something surprises you.

+ *Each line with a `sw_state` has its own state.* It doesn't need a function or a `sw_div` of its own. Skipping one
  with an `if` does nothing to the others. (In React it would, which is why hooks can't go in an `if`.)
+ *When the same line runs more than once in a frame, Swan counts.* The first time gets one state, the second time
  another. This is how the two towns above work: `place` is called from two lines, but its `sw_state` is on one. The
  counting starts again in each `sw_div` and `sw_key`.
+ *When earlier ones can come, go or move, use `sw_key`.* Otherwise the counting goes wrong:

  ```c
  if (show_banff)
      place(ui, "Banff");
  place(ui, "Jasper"); /* the second, but the first without Banff */
  ```

  Hide Banff, and Jasper gets Banff's state. A `sw_key` around each one keeps them apart, and changes nothing about the
  layout. Section~#num(<sec:keys>) shows how. A `sw_div` around each doesn't help, because Swan counts those too.
+ *State that a frame doesn't ask for is gone.* One frame is enough. That is why the pointer may not be kept: what it
  points to may have been freed.

Swan can't warn you when a key is missing, so think of it whenever a list can change. A list that only grows or
shrinks at the end is fine without.

Two more things to know. With `--watch`, your struct starts again when you save the file, but `sw_state` keeps its
value, unless you added or removed a line above it. And in a control that you draw yourself, `sw_state` can belong to the
drawing: see Appendix~#num(<app:controls>).

== On or off

For a choice that stays, use `sw_checkbox`. Give it some text and the address of a `bool`:

#step("act-check", 4)

`&c->open` means "where `open` is kept". The checkbox needs that so that it can change it. A
click on the text counts as well.

== One of several

Radio buttons share one number. Each has its own value, and the one that matches is picked:

#step("act-radio", 4, 5)

Click Small, and `size` becomes 0.

== Sliders

`sw_range` is a slider. Drag it, and the number follows:

#step("act-range", 8)

The number goes from 0 to 100. The slider changes it for you, so often there is nothing more to do. When there
is, ask in the same way as with a button. These controls return true when someone just changed them:

```c
if (sw_range(ui, &c->volume, sw_s.w_full))
    set_volume(c->volume);
```

== Showing progress

`sw_progress` draws a bar that is filled from 0 to 100. It only shows a number, so you can't click it
or drag it:

#step("act-progress", 4)

A button can change the number:

#step("act-progress-btn", 5, 6)

At 100 the bar is full, but the button would keep adding. `sw_s.disabled` turns a button off when
something is true. It goes gray and ignores clicks:

#step("act-disabled", 6)

== Typing

`sw_input` is a text field. The text is kept in your struct, and you say how much fits:

#step("act-input", 5)

Click the field and type, and the label follows.

To do something when Enter is pressed, ask right after the field:

#step("act-submit", 6, 7)

Swan takes care of the cursor, selecting, scrolling, undo and the clipboard. People can also move between fields with
Tab. Accents typed with two keys work too, as does the Compose key.

For longer text, use `sw_textarea`. It works the same way, but Enter starts a new line, and long lines
wrap:

#step("act-textarea", 4)

It scrolls when the text is taller than the box. Set `sw_s.h` for another height, or give it
`sw_s.flex_1` to fill the window. Since Enter is taken, `sw_input_submitted` tells you about
Ctrl+Enter here.

Numbers look best on the right. `sw_s.text.right` puts them there, and `sw_s.px` is the space
beside the text. A `sw_s.ghost` field has no box, so with `sw_s.px(0)` its text lines up with the
labels around it.

#heading(level: 3, numbering: none)[Typing from code]

A button can type too, as a key pad or an emoji picker does. Call `sw_input_insert` after the field:

```c
sw_input(ui, s->text, sizeof s->text, sw_s.text.right);
if (sw_btn(ui, "7"))
    sw_input_insert(ui, "7");
```

It goes where the caret is, or replaces what is selected, and can be undone. The field gets the focus. Swan
draws again at once, and in that frame `sw_input` returns true, just as if someone had typed the 7. So
the code you have for typing also takes care of the button. `sw_input_backspace` is the Backspace key. To
replace or delete something else, select it first with `sw_input_select`.

== Keyboard shortcuts

`sw_shortcut` is true when someone presses the keys you name:

#step("act-shortcut", 4, 5)

Others are written like `"ctrl+shift+f"`, `"f5"` and `"escape"`. A text field someone is typing in
keeps the keys it needs, such as letters and Ctrl+C. `showcase/editor.c` is a whole code editor made with a
text area and shortcuts.

== Controls in a list <sec:keys>

Controls can go in a loop. Here each town is a button:

#step("act-loop", 6, 7)

All three come from the same line of code, so Swan tells them apart by their order. That is fine for a list that
never changes. But if Banff goes away, Calgary becomes the first, and Swan takes it for Banff. If you were in the
middle of a click, it could land on the wrong town.

`sw_key` fixes that. It gives each item a name that stays with it:

#step("act-key", 7)

The key is a number that belongs to the item, such as its id. Two items in the same list can't have the same
one. Here `i` is fine, because the towns stay where they are in the array. If you sort or delete from the
array itself, use an id.

A list needs keys for `sw_state` too, just as in React. Say that each town is a `place` from
Section~#num(<sec:state>), and that Jasper, the last one, is open:

```c
for (int i = 0; i < count; i++)
    sw_key(ui, towns[i].id)
        place(ui, towns[i].name);
```

If Banff goes away now, Jasper is still open. Without the `sw_key`, each town would get the state of the one before
it. Jasper would close, because it got Calgary's. Putting each one in its own `sw_div` doesn't help, because Swan
counts those in order too.

== Putting it together: a search box

This one uses a field, a list and keys. Typing narrows the list, and Enter picks the first match:

#listing("../examples/search.c", lines: (38, 58), name: "examples/search.c", "search")

#shot("search", 1080, scale: 0.18)[Typing `cal` and pressing Enter in `search.c`]

#lead[To try it from Swan's source, run the commands below. Type `cal` and press Enter. Calgary stays
in the results and appears below as your choice.]

```console
$ cd examples
$ ../cli/swan run search.c
```

The button comes first in its condition, so it is always drawn. If `enter` came first, C would skip the
button on the frame when you press Enter.

#heading(level: 3, numbering: none)[Keys in a text field]

#small[
/ Focus: Click a field or use Tab and Shift+Tab to cycle through fields.
  Tabbing selects the text. Escape leaves the field.
/ Selection: Drag across text, or hold Shift while using the arrow keys,
  Home or End. Ctrl+A selects the whole line.
/ Editing: Backspace removes the previous character and Delete removes
  the next one. Ctrl+C, Ctrl+X and Ctrl+V copy, cut and paste plain text.

For a button that copies something, no text field is needed: `sw_copy(ui, text)` puts text on
the clipboard when a button is clicked or a shortcut pressed.

Clipboard transfers handle up to 4096 bytes on Linux. Paste takes as much
of the first line as fits, keeping UTF-8 code points intact. The editor moves
by code point, so a letter and a combining accent can take two steps.
The built-in font has the letters of European languages (Latin, Greek and Cyrillic) and of Vietnamese. Input
methods, as for Chinese, are still future work.

]

== Where to go from here

That is all of it: show your data, and change it when a control says it was used. The next chapter has more
controls, and they work the same way. When none of them fits, Appendix~#num(<app:controls>) shows how to make your
own.

= More Components <chap:components>

The last chapter had what a browser gives you. This one has what people usually add to it with a component
library. If you know DaisyUI, most of the names are the same.

You only pay for what you use. When `swan build` makes your app, it leaves out every component that the app
never calls. An app without a graph has no graph code in it, so having more to choose from doesn't make your
app any bigger.

These examples need a few more things in the struct:

```c
    int tab;
    int guests;
    float x, y;

/* ...and in main: */
struct counter counter = { .volume = 40, .guests = 2 };
```

== Toggle

A checkbox that looks like a switch. This one changes the theme:

#step("cmp-toggle", 4)

== Tabs

Give `sw_tabs` an array of names, how many there are, and where to keep the number of the one that is
picked. They count from 0. Then draw what belongs to it:

#step("cmp-tabs", 5)

== Collapse

A line that opens and closes. It returns true while it is open, so what goes inside is an `if`:

#step("cmp-collapse", 3, 5, with-next: true)

#after("cmp-collapse-2")[
  Click it, and the slider is gone.
]

The volume is the app's, so it is in the struct. Whether this section is open matters to nothing else, so that is
for `sw_state`, from Section~#num(<sec:state>).

== Stepper

For small whole numbers. After the number come the lowest, the highest and how far each click goes:

#step("cmp-stepper", 6)

At either end, that button turns itself off.

== Pad

A dot you can drag both ways, for two values at once. They go from 0 to 1, with 0,~0 at the lower left:

#step("cmp-pad", 4)

== Icons

Swan comes with the Lucide icons. They have a header of their own, so add it at the top of your file:

```c
#include "swan-icons.h"
```

Then use them by name:

#step("cmp-icon")

To find one, search #link("https://lucide.dev/icons"). If its name has a `-` in it, write `_`. There
are more than two thousand, but your app only contains the ones you use.

A button can have one too. Leave its text empty for a button with only an icon:

#step("cmp-icon-btn", 3, 4)

== Pictures

`sw_img` shows a PNG, JPEG or SVG file:

```c
sw_img(ui, "/home/me/cover.jpg", sw_s.w(40), sw_s.h(40), sw_s.rounded.lg);
```

With only a width or a height, the picture keeps its shape. If you give both and its shape is another, it fills
the box and the edges are cut off. With `sw_s.object_contain` you see all of it, with room beside it.

A large photo takes a moment to read. Swan does that beside your app, so the window goes on working, and
its place is a plain box until it is there. It stays a plain box if the file is missing or broken, and the
terminal says why. If the file changes, the next frame shows the new one.

An SVG is drawn at the size you show it, so it is sharp at any size. Swan draws shapes, lines, colors and
gradients. It doesn't draw text, clipping, masks, filters or style sheets. If a file has any of those, the terminal
says which, so look there when a logo isn't what you expected.

A file on your disk isn't there on someone else's. For a logo, put it in the program itself, with a line at the
top of your C file:

```c
SW_IMAGE(logo, "logo.png");
```

The file is looked for in your project's folder. Then use its name instead of a path:

```c
sw_img(ui, logo, sw_s.w(12));
```

An app without pictures gets nothing of this in it. One with them is about 80 KB larger, plus
what you put in with `SW_IMAGE`.

== Badge

A small label for a count or a status:

#step("cmp-badge", 4, 5)

== Alert

A message that people should notice. Say what kind of news it is with a color:

#step("cmp-alert", 7)

== Divider

A line between two parts. Pass `""` to leave out the text:

#step("cmp-divider", 3)

== Stat and radial progress

A stat is one number that matters, with a title above it and a note below. `sw_radial_progress` is
`sw_progress` as a ring:

#step("cmp-stat", 5, 6)

== Graph and waveform

- `sw_graph` draws percentages as bars, oldest first. Add `sw_s.dotted` for a
  grid of dots.
- `sw_waveform` draws audio samples from −1 to 1. Add `sw_s.dotted` for a
  grid of dots and `sw_s.filled` to mirror each column around zero.

#listing("tutorial/src/widgets-components.c", lines: (17, 29), "widgets-components")

#shot("widgets-components", 1320)[`widgets-components.c`: icons, a graph and two waveforms]

== See them all

One of the examples in Swan's source has every control in it. Make its window wider and narrower, too:

```console
$ cd examples
$ ../cli/swan run components
```

= Reading the system <chap:system>

`draw` should only _show_ state. It must not read the clock, a file or a socket. That
work belongs in callbacks. Swan calls your `start` function once, and `start` says what the
app reacts to. Most apps need one line: `sw_io_every(io, 1000, tick)` calls `tick` before the
first draw and then every 1000 milliseconds. `tick` reads the world into your state and returns
`true` if anything changed.

That return value is the whole trick. If a callback returns `false`, swan does not draw, and an
idle bar costs close to nothing.

Some things can tell you when they change, and then you don't need a timer:

- `sw_io_watch(io, path, fn)` calls `fn` each time a file or folder changes.
- `sw_io_watch_devices(io, "power_supply", fn)` calls `fn` when the kernel reports a
  device added, removed or changed, such as a charger plugged in. Other names include `"usb"`,
  `"block"` and `"net"`.
- `sw_io_read(io, fd, buf, len, fn)` reads from a pipe, socket or file without blocking, and
  calls `fn` when the data is in `buf`. Call it again from `fn` for more, or use `sw_io_stream`, which goes on
  by itself until the end. `sw_io_write` writes in the same way.

The kernel does not report changes in `/proc` and `/sys`, so CPU and memory readings
still need a timer. A battery reports its charger at once but perhaps not every percent. So the battery
example, `examples/battery.c`, watches the device and also checks every 30 seconds.

Every call returns an id, and `sw_io_cancel(io, id)` stops it.
Section~#num(<sec:uring>) shows how the waiting works.

Callbacks are for looking at the world, not for moving things. Something that moves by its own rules, such as a
weight on a spring, goes in another function, `step`:

```c
static bool step(void *data) {
    struct weight *w = data;
    w->speed = (w->speed + (w->goal - w->x) * 0.03f) * 0.93f;
    w->x += w->speed;
    return fabsf(w->speed) > 0.001f; /* still moving? */
}
```

Set it as `.step` in `sw_app`. Swan calls it 60 times a second, however often it draws, so the speed is the
same on every machine. When it returns `false`, Swan stops calling it until a click, a key or a callback makes
the app draw again.

== A clock

#lead[The clock builds a _candidate_ state, compares it with the current one, and copies it over only if
they differ. Its timer runs four times a second, but it redraws only when the time or date changes.]

#listing("tutorial/src/clock.c", lines: (11, 25), "clock")

#listing("tutorial/src/clock.c", lines: (37, 40), "clock-start")

#shot("clock", 720)[`clock.c`]

== Example: Reading memory usage

Linux readings come from a part of Swan that we call Swan Sys, whose names start with `sw_sys_`. A reader is a function that fills
a struct you own. Call it from a timer, check the return value, and keep the result in your state.
This example reads RAM with one function, `sw_sys_read_memory`.

#lead[The callback compares only the whole percentage the window shows, so the window redraws when that
number changes and not on every read. Until the first successful read, `draw` shows dashes.]

#listing("tutorial/src/memory.c", lines: (10, 23), "memory-tick")

#listing("tutorial/src/memory.c", lines: (25, 36), "memory-draw")

#shot("memory", 720, scale: 0.4)[`memory.c`: RAM as a percentage and a bar]

== Two samples for CPU

#lead[Memory use is a snapshot. CPU use measures change over time. On the first call, the reader saves the
counters with `sw_sys_read_cpu`. On the second, it can say how much of the interval the CPU
spent busy. Until `ready` is true there is no percentage to show, and drawing zero would claim the
CPU was idle. The window shows dashes until then.]

#listing("listings/readings.c", lines: (10, 16), "readings-tick")

#shot("readings", 540, scale: 0.4)[`readings.c` after the second reading: CPU and RAM]

Swan Sys has readers for disks, the network, the battery, temperature, uptime and processes. Each one
follows the same pattern. Appendix~#num(<app:system>) lists them, with the rules for keeping state between
readings and for keeping the window responsive.

== Under the hood: io\_uring <sec:uring>

An idle Swan app is asleep. It has to wake up when you move the mouse, when a timer is due, when a file
changes and when a pipe has data, and it should use no CPU until then. Swan waits for all of these in one
place, with a part of Linux called _io\_uring_. You never call it yourself, but knowing how it works
explains the rules for `sw_io_read`.

#heading(level: 3, numbering: none)[Two queues]

The usual way to read is to ask the kernel and wait for the answer. With io\_uring, a program and the
kernel share a piece of memory that holds two queues, each a ring that starts again at the front when it
reaches the end. That is where the name comes from.

- The *submission queue* holds requests: "read up to 256 bytes from this pipe into this
  buffer."
- The *completion queue* holds results: "that read is done, and it got 64 bytes."

One system call hands over new requests and sleeps until there is a result. The older `poll` only says
that a file is _ready_, and the program must then read it. It is also no help with ordinary files,
which always count as ready even when the disk is slow. With io\_uring, the read itself happens while the
app does something else.

#heading(level: 3, numbering: none)[What Swan does with it]

Each app has one ring, and one loop that goes round like this:

+ Draw a frame, if something changed.
+ Put the new requests in the submission queue: tell me when the compositor has sent something, and
  do the reads that the app asked for.
+ Sleep until a result arrives or the next timer is due.
+ Collect the results, and handle the mouse, the keyboard and other messages from the compositor.
+ Run your callbacks. If one returns `true`, there is a frame to draw.

These are the calls from the start of this chapter, and what is behind them:

#columns-of(
  (auto, auto),
  [`sw_io_every`], [no request: the next timer decides how long to sleep],
  [`sw_io_read`], [a read from your file, pipe or socket],
  [`sw_io_watch`], [a read from _inotify_, where the kernel reports changed files],
  [`sw_io_watch_devices`], [a read from a _netlink_ socket, where it reports devices],
)

Pasting text uses `sw_io_read` too, so a slow program on the other end can't freeze your window.

Your callbacks run one at a time, on the same thread as `draw` and never during it. So you don't need
locks, but a callback that takes long still holds everything up. The readers in Swan Sys are ordinary
function calls and don't use the ring.

#heading(level: 3, numbering: none)[Example: Following a command]

This app shows what `ping` prints, as it prints it. `popen` starts the command and gives us a pipe
to read from:

#listing("listings/ping.c", lines: (7, 30), "ping")

There is no timer. The app sleeps until `ping` prints something. Two rules follow from how the ring works:

- *Leave the buffer alone until the callback runs.* The kernel can write to it at any time before
  that, so it belongs in your state and not in a local variable of `start`. Here `got` copies the
  text out before it asks for more, because `draw` can run while the next read is waiting.
- *One request, one result.* `sw_io_read` calls back once, so `got` asks again. (`sw_io_stream` would do that for us.)
  When `n` is 0 the command has ended, and a negative `n` is an error.

To stop early, keep the id that `sw_io_read` returns and pass it to `sw_io_cancel`. When that returns,
the kernel is done with the buffer, and you can free it and close the file.

#heading(level: 3, numbering: none)[When it isn't there]

Swan needs Linux 5.11 or later. Some systems also turn io\_uring off, and containers often block it.
The app then says so and stops, as there is no second way to wait. To see whether it is turned off:

```console
$ sysctl kernel.io_uring_disabled
kernel.io_uring_disabled = 0
```

0 means that every program may use it, 1 that only some may, and 2 that none may. Kernels before 6.6
don't have this setting. `swan agent shot` works without io\_uring. It runs the timers but no reads, so
`ping.c` would show "Waiting...".

There is nothing to install. The code that talks to the ring is `src/core/io.c`, and the parts of the
_liburing_ library that it needs are built into Swan.

= Work that takes a while <chap:tasks>

Some work outlasts a frame: reading a long log, searching, unpacking a file. The window should stay awake
meanwhile, show how far it is, and have a Cancel button that works. That is what a _task_ is for.

Most of this work is waiting, for a disk or another program. Swan's one thread is good at that: the kernel
does the reading, and your callbacks only look at what arrived. Work that keeps the processor busy is different, and gets a
thread of its own in section~#num(<sec:work>).

A task belongs to a part of the window, as `sw_state` does. Ask for it in every frame, with the struct that the work
fills in. The example `examples/length.c` counts the bytes of a file:

#listing("../examples/length.c", lines: (44, 58), name: "examples/length.c", "length-draw")

`task->status` is `SW_TASK_IDLE`, `SW_TASK_RUNNING`, `SW_TASK_DONE`, `SW_TASK_ERROR` or
`SW_TASK_CANCELLED`, and after an error `task->error` says what went wrong. `task->state` is the struct, with what the
work has put in it so far. `draw` only reads it.

== Starting

Everything about the work is in one struct: what only the work needs, such as the buffer for reading, and what `draw`
shows.

#listing("../examples/length.c", lines: (8, 13), name: "examples/length.c", "length-struct")

`sw_task_run(task, load, NULL)` makes a new one, and calls `load` at once to start the work:

#listing("../examples/length.c", lines: (15, 42), name: "examples/length.c", "length-load")

- `io` is this run of the task. What you start with it belongs to the run, and ends with it.
- `sw_io_stream` reads the file a piece at a time, and calls `got` for each. It returns at once, and the kernel does the
  reading.
- `sw_io_cleanup` says what to do at the very end, however the run ends: here, close the file. With several, the last one goes first.

The last argument of `sw_task_run` is for starting values. Swan copies them into the new struct, which is otherwise all zeros.
`examples/reader.c` passes the path that was typed:

```c
sw_task_run(task, read_file, &(struct reader){ .path = field->path });
```

If the task was still busy, that run is cancelled first. A new run starts with a new struct, so what should outlast it
goes in a `sw_state`: what is typed, or an old result to show until there is a new one.

== Going on, and ending

Each piece is in `buf` when `got` is called, and stays there until `got` returns. At the end `n` is 0. An error fails the
task, with the system's message, so there is nothing to check.

`got` changes the struct and returns `true`, which means that there is something new to draw. It is not a draw
by itself: Swan draws when the next frame is due, however many pieces have arrived. Return `false` if nothing on the screen has changed.
The two never run at the same time, so there is nothing to lock.

End the run with `sw_task_done` or `sw_task_fail(io, "what went wrong")`. Both draw by themselves. The struct
stays, so `draw` can go on showing the result until the task is run again.

A run goes on until you end it. So when one of its functions returns, there must be something left to wait for, or the
run must be over. Otherwise nothing would ever call it again, so Swan fails the task and says why in the terminal.

Two more examples work this way. `examples/pipe.c` waits for messages and has a timer in the same run, and `examples/reader.c` shows the
last lines of a file, or of whatever is piped into it.

== Not too often

A number that changes 30 times a second is hard to read. `.max_fps` limits how often the work can cause a frame:

```c
sw_task *task = sw_task(ui, struct load, .max_fps = 5);
```

The functions of the run don't change. If there is something new too soon after the last frame, Swan waits a little and
then draws the latest. So the last change is never missed, and the end of the work is always drawn at once. The rest of the window is as quick as before.

== Stopping

`sw_task_cancel(task)` stops the run and leaves what it has found. `sw_task_reset(task)` also goes back to
`SW_TASK_IDLE`, with an empty struct. A run is cancelled too when its part of the window is no longer drawn. In each
case none of its functions is called again.

A read may still be with the kernel at that point. Swan keeps the struct until the kernel is done with it, and only then
calls the cleanup. That is why the buffer is in there, and not in a `sw_state`.

== Waiting for the typing to stop

A search usually starts by itself. `sw_s.debounce(300)` on a `sw_input` makes it return `true` once, when nothing has been
typed for 300 milliseconds. The text itself still changes at once. Enter doesn't wait, and nor does emptying the field.

== One step after another

Some work has steps that need the one before: open a file, read it, then make a preview. Asking for all three at
once would preview an empty buffer. Keep the next step in the run's struct, and give each step the
same function to call when it is ready:

```c
static bool import_next(sw_io *io, void *data) {
    struct import *s = data;
    bool queued = false;

    switch (s->next) {
    case OPEN:
        s->next = READ;
        queued = open_file(io, s, import_next);
        break;
    case READ:
        s->next = PREVIEW;
        queued = read_samples(io, s, import_next);
        break;
    case PREVIEW:
        s->next = FINISH;
        queued = make_preview(io, s, import_next);
        break;
    case FINISH:
        sw_task_done(io);
        return true;
    }
    if (!queued)
        sw_task_fail(io, "Couldn't schedule the next step");
    return true;
}
```

The three helpers are yours. Each returns `true` if it has asked for something, with `sw_io_read` or `sw_io_defer`,
and calls `import_next` later, once, or `sw_task_fail`. If the task is cancelled, none of them is called again.

== A little at a time

Sometimes the data is there and has to be gone through, such as a few thousand rows. That can take more than a frame, but not
long enough to be worth a thread. Do some, and let Swan call you again for the rest:

```c
static bool parse_some(sw_io *io, void *data) {
    struct parse *p = data;
    for (int i = 0; i < 200 && p->next < p->count; i++)
        parse_row(p, p->next++);
    if (p->next == p->count)
        sw_task_done(io);
    else if (!sw_io_defer(io, parse_some))
        sw_task_fail(io, "Couldn't go on");
    return true;
}
```

`sw_io_defer` calls a function once, a moment later. In between, Swan handles the mouse, runs the timers and
draws. `sw_io_after(io, ms, fn)` waits longer.

This keeps the window awake, but it saves no work. The processor is as busy as before, on the same thread that draws. If all of
it together takes more than a tenth of a second, use a thread.

== Keeping the processor busy <sec:work>

`sw_task_run_thread` calls one function on a thread of its own, and when it returns, the task is done. `examples/worker.c` finds
the smallest factor of a number, which takes about ten seconds for the one it starts with:

```c
sw_task_run_thread(task, find_factor, &(struct job){ .number = number });
```

#listing("../examples/worker.c", lines: (8, 12), name: "examples/worker.c", "worker-job")

#listing("../examples/worker.c", lines: (19, 44), name: "examples/worker.c", "worker-functions")

It is much like running another program. It gets a copy of the struct, with `number` filled in, and works on that. When it
returns, Swan copies the struct to `task->state`, and `draw` finds the answer in `factor`.

A function that gets a `sw_thread` is on a thread, and one that gets an `io` isn't.

#heading(level: 3, numbering: none)[Showing how far it is]

Until then, `draw` doesn't see what the thread does with its copy. `sw_thread_show` sends it the struct as it is now, and goes on at once.
Here that is at each new percent. If the window is busy and several are waiting, only the newest is kept. `.max_fps` works
here too.

`examples/find.c` searches ten million file names as you type, and shows the first ones while it is still looking:

#listing("../examples/find.c", lines: (30, 49), name: "examples/find.c", "find-scan")

#heading(level: 3, numbering: none)[Cancelling]

Nothing can stop a function from outside. When the task is cancelled, the window goes on at once, but the
thread keeps running. Closing the window waits for it. So look at
`sw_thread_cancelled(thread)` now and then, and return if it is true. What it has done since the last `sw_thread_show` is dropped.
A call into a library can't look, and runs to its end.

#heading(level: 3, numbering: none)[What can go wrong]

With a copy on each side there is nothing to lock, as long as they share nothing else:

- *Put values in the struct, not pointers.* Only the struct is copied, not what a pointer in it points to. That is why the search has
  a `char query[64]`: a pointer to the text field would let the thread read it while you type.
- *Leave out global and `static` variables*, and C functions that use them, such as `strtok` and `localtime`.
- *No `ui` and no `io`.* They belong to the window's thread.

So use a thread when the processor is busy, and not to wait for a file or a pipe. `sw_io_stream` does that without any of this.

#heading(level: 3, numbering: none)[Several at once]

To use several cores, or a thread next to some reading, start with `sw_task_run` and call `sw_io_thread` yourself, once for each part of
the work. There the threads work on the struct itself, not on a copy, so `draw` has to leave alone what they
write until they are done. `swan.h` has the details.

== Something that runs by itself <sec:channels>

`sw_task_run_thread` suits a function that gets its data, does its work and returns. An audio engine is different. It never
returns, and it has to be on time: a sound card wants the next 5 milliseconds of music, again and again, even while the window is busy drawing.
It isn't work that a part of the window started, but a system of its own that the app talks to.

Two threads must not touch the same data, so each side keeps its own and they send each other messages. That is known
as the _actor model_. A _channel_ carries the messages one way: it is a queue with a fixed number of places, with one thread that
sends and one that receives. For both ways, use two.

`examples/metronome.c` has three parts: the metronome, a wrapper around it, and the app.

#heading(level: 3, numbering: none)[The metronome]

It gets commands, and sends beats:

#listing("../examples/metronome.c", lines: (19, 32), name: "examples/metronome.c", "metronome-types")

It runs on a thread of its own. Its state is in local variables, so nobody else can reach it. Before each block of sound it
reads its messages, and it never waits for any:

#listing("../examples/metronome.c", lines: (39, 59), name: "examples/metronome.c", "metronome-engine")

`sw_channel_receive` returns `false` if the queue is empty, and `sw_channel_send` if it is full. Both copy the message.
What a pointer in it points to isn't copied, so send numbers and small structs.

#heading(level: 3, numbering: none)[The wrapper]

The app doesn't use the thread or the struct itself, but calls a few ordinary functions:

#listing("../examples/metronome.c", lines: (65, 99), name: "examples/metronome.c", "metronome-wrapper")

`metronome_set_tempo` only posts a message. The metronome gets it a moment later. `metronome_stop` waits for the thread to
end before it frees what the thread was using.

#heading(level: 3, numbering: none)[The app]

The app listens to the beats, and keeps the last one in its own state for `draw`:

#listing("../examples/metronome.c", lines: (103, 133), name: "examples/metronome.c", "metronome-app")

`sw_io_drain` receives for you. It calls `heard` for each message, in order, on the window's thread. `heard` copies what it
needs, as the message is gone when it returns. Swan calls `start` once, when the window opens, if it is in the `.start` of
`sw_run`. This isn't a task, because it has no end: what is there as long as the window is belongs to the app.

`main` starts the metronome before the window opens, and stops it when `sw_run` has returned:

#listing("../examples/metronome.c", lines: (135, 150), name: "examples/metronome.c", "metronome-main")

There are two ways to listen:

#columns-of(
  (auto, auto),
  [`sw_io_drain(io, ch, 16, fn)`], [looks every 16 milliseconds. Sending costs the other thread next to nothing, so use this for audio.],
  [`sw_io_listen(io, ch, fn)`], [sleeps until something is sent. Sending may make a system call to wake the window. Call it before the other thread starts.],
)

#heading(level: 3, numbering: none)[Good to know]

- *A sent message is only queued.* If the window has to know that the engine did something, have the engine say so in the
  other channel.
- *Show the engine's time, not yours.* A beat carries the frame it was played at. When the window hears about
  it depends on when the window had time.
- *Decide what happens when it is full.* Here a beat is dropped, as the next one replaces it. The tempo on screen only
  changes if the command was sent.

== Which one?

#columns-of(
  (auto, auto),
  heads: ([The work], [What to use]),
  [Waits for a file, pipe or socket], [`sw_io_stream` to read, `sw_io_write` to write],
  [Takes a few milliseconds], [nothing special: do it in the callback],
  [Takes up to a tenth of a second], [`sw_io_defer`, a little at a time],
  [Takes longer, or is a library call that waits], [`sw_task_run_thread`],
  [Has to be on time, such as audio], [a thread and channels, with `sw_io_drain`],
)

The times are for all of it together, on a slow machine you want to support. All but the last go well with a
`sw_task`, which keeps track of the status and of cancelling.

== Older names

The calls that take an `io` now all start with `sw_io_`. In an app from before that, `sw_every`, `sw_read`,
`sw_watch`, `sw_watch_devices`, `sw_cancel` and `sw_keep_int` and its siblings need the new prefix: `sw_io_every`,
`sw_io_keep_int` and so on. They work as before.

= Bars and corners <chap:docks>

A bar along the top of the screen, or a clock in a corner, isn't a window like the others. It has no title bar, it
isn't tiled, and it stays where you put it. In Swan it is an ordinary app with one more line in `start`:
`sw_dock` says which side or corner of the screen it belongs to.

== A bar

#lead[This is the clock of the last chapter as a bar. `draw` is a row with a spacer in the middle.]

#listing("tutorial/src/dock-bar.c", lines: (26, none), "dock-bar")

#shot("dock-bar", 1280)[`dock-bar.c`, on a narrow screen]

The app has no `.width` or `.height`, so the bar is as long as the screen and as thick as its content.
`sw_s.p(0)` removes the window's padding, so that the bar reaches the edges.

`SW_DOCK_TOP`, `SW_DOCK_BOTTOM`, `SW_DOCK_LEFT` and `SW_DOCK_RIGHT` are bars, and other windows keep clear of them. If a
bar grew thicker, they would all move, so make things wider instead, as `examples/bar.c` does.

== A corner

#lead[`SW_DOCK_TOP_RIGHT` and the other three corners are different: the app is _over_ other windows and reserves no
space. So it has room to open something. A click on this clock shows the date below it.]

#listing("tutorial/src/dock-corner.c", lines: (26, none), "dock-corner")

#shot("dock-corner", 480)[`dock-corner.c` after a click]

The window is as large as it will ever need to be, and `sw_s.bg.transparent` hides the part that isn't in use.
Where nothing is drawn, clicks go to the window below.

== Good to know

- *Clicks at the very edge count.* Push the mouse all the way up and click, and you hit what is there. For that, give the
  window `sw_s.p(0)`, and make what can be clicked as tall as the bar, with `sw_s.h_full`. `examples/bar.c` does both.
- *The keyboard stays where it was.* Clicking a dock doesn't take the keyboard from the window you are typing
  in, unless the dock has a text field. So `sw_shortcut` does nothing in a dock without one.
- *Choosing a monitor.* The compositor picks one. To choose it yourself, start the app with its name:
  `SWAN_MONITOR=DP-3 ./dock-bar`. When a monitor is unplugged, its dock moves to another, but one that
  you chose this way waits for its monitor to come back.
- *One monitor each.* For a bar on two monitors, start the app twice, each with its own `SWAN_MONITOR`.
- *Not in GNOME.* Hyprland, Sway, niri and KDE have docks. GNOME doesn't, so there it is an ordinary window.
- *Every day.* Chapter~#num(<chap:install>) shows how to install it and start it with your session.

= Remembering settings <chap:settings>

An app forgets its state when it closes. Name the settings to keep in `start`, and Swan does the
rest:

```c
static const char *const formats[] = { "STD", "FIX", "SCI" };

static void start(sw_io *io, void *data) {
    struct calc *c = data;

    sw_io_keep_choice(io, "format", formats, 3, &c->prefs.format);
    sw_io_keep_int(io, "places", &c->prefs.places, 0, 11);
    sw_io_keep_bool(io, "radians", &c->prefs.radians);
}
```

Each call puts the saved value in the state at once. If there is none, or it doesn't fit, what you set in
`main` stays. After that, Swan notices when the value changes, wherever your code changes it, and
saves it within about half a second. `draw` stays as it was, so
`sw_tabs(ui, formats, 3, &c->prefs.format)` is all a setting needs on screen. There is also
`sw_io_keep_text`, for what someone types.

It is tidy to keep the settings in a struct of their own, inside the state. Then it is plain which part
of the state is saved:

```c
struct prefs { int format, places; bool radians; };
struct calc { struct prefs prefs; /* and the rest */ };
```

== Where they are

An installed app keeps them in `~/.config/NAME/NAME.toml`. It is a small text
file, and you can edit it while the app is closed:

```txt
format = "SCI"
places = 5
```

An app that is still in its project folder keeps them there, in `.build/NAME.prefs.toml`, whether
you start it with `swan run` or build it and run `./NAME`. So trying things out never touches the
settings of the app you use every day. It also means that after changing a default in your code, you may
still see the value from an earlier run. The app says so when it starts. Delete the file, or leave it out
for once:

```console
$ SWAN_PREFS_FILE= swan run calculator
```

To try a new version with your real settings, copy the installed app's file over the project's.

== When the app changes <sec:settings-versions>

Settings are saved by name, so there is no version number to look after:

/ A new setting: starts at its default.
/ A setting you remove: stays in the file, unused, in case someone goes back to an older version.
/ A new default: applies to everyone who never changed the setting.
/ New or reordered choices: are fine, as a choice is saved as its text. One that is gone becomes the
  default.
/ A new meaning,: such as minutes instead of seconds, needs a new name. Otherwise an old 30 turns
  into half an hour.

This is for a handful of settings. Documents belong in files of their own, and passwords in neither.

= Making it cheap: caching <chap:caching>

#lead[Swan repaints only what changed, but a panel that updates ten times a second can still repaint a
lot. For a part that rarely changes, give a div a version number.]

#listing("tutorial/src/cache.c", "cache")

#shot("cache", 840)[`cache.c`]

`sw_s.cache(version)` reuses the container's pixels until the `uint32_t` changes. Bump
the version when the _contents_ change. In the example, the tick counter changes ten times a
second, and the level panel is painted only when you press Raise. Nested versions are independent: a
new inner version repaints just the inner region, a new outer version repaints both.

Two rules keep it correct:

- The version must describe the _content_ across frames, not just "it changed this
  frame". Each Wayland buffer can hold something different from the previous one, so a
  one-frame dirty flag can miss updates.
- Painting inside a cached container is clipped to its bounds. Leave room for text and custom
  drawings.

`draw` still runs every frame, as do layout and button handling. Caching saves the
_painting_, which is the expensive part.

= Drawing with shaders <chap:shaders>

A shader is a small function that decides the color of one pixel. The GPU runs it for every pixel, thousands
at a time, so it can draw things that would be slow in any other way: light, water, clouds, fractals.

You don't need to know any graphics to write one. This chapter starts with a single line. By the end you will have
a pond that you can drop stones in.

Shaders are written in a language called Slang. It looks a lot like C. They are still experimental in Swan, so
the details may change.

== What you need

Shaders need a few more tools than the rest of Swan. `swan doctor` lists them under "Shaders", and
gives you the command to install what is missing. You also need a GPU with a Vulkan driver, which most Linux
desktops already have. Appendix~#num(<app:needs>) has the whole list.

== Your first shader

This is a whole shader:

#raw(lines-of("tutorial/src/pond-start.c", 3, 7), lang: "c", block: true)

`SW_SHADER` gives it a name, `pond`. What is inside isn't C, but Slang. `main` is called for
each pixel, and returns its color.

A `float4` is four numbers: red, green, blue, and how solid the color is. `f.theme.primary` is the
first three, your theme's primary color. The `1` means completely solid. So this shader says: "whichever pixel
you are, be primary."

To see it, put it in an app. In your project's folder, make a new file called `pond.c`:

#listing("tutorial/src/pond-start.c", "pond-start")

`sw_shader` draws it. It takes styles like everything else, and `sw_s.flex_1` lets it fill the
window. Run the app, and leave it running:

```console
$ swan run pond.c --watch
```

#shot("pond-start", 640, scale: 0.27)[`pond.c`: every pixel gets the same color]

Try `f.theme.accent` instead, and save. All of the colors in `sw_c` are there. The names are written
a little differently: `sw_c.base_300` is `f.theme.base300`.

From here on, we only change the shader. The rest of the file stays as it is.

== Where am I?

Every pixel runs the same code, so how can they get different colors? Each one knows where it is. `f.uv.x`
is 0 at the left edge and 1 at the right:

#step("gpu-blend", 6)

`mixOKLab` mixes two colors. The last number says how much of the second one to use. So the left is all
primary, the right is all accent, and the middle is half of each.

Change `f.uv.x` to `f.uv.y`, and it goes from top to bottom.

== A circle

`f.at` says where the pixel is too, but measured from the middle, where it is 0,~0. The top is −1 and the
bottom is 1. `length` turns that into a distance, and with a distance you can make a circle:

#step("gpu-circle", 6)

Read it as one pixel would: "How far am I from the middle? Less than 0.6? Then I'm primary."

That is how most shaders work. You don't draw a circle. You ask each pixel whether it is in one.

== Soft edges

`smoothstep` goes smoothly from 0 to 1. Here that happens between 0.3 and 0.8. We use it for the fourth
number, so the circle fades away and the window shows behind it:

#step("gpu-soft", 5, 6)

Bring 0.3 and 0.8 closer together, and the edge gets sharper.

== Glow

The theme has a color for every amount of light. `f.theme.glow(0)` is the background, and
`f.theme.glow(1)` is the brightest. The middle of the window should be brightest, so give it `1.0 - d`:

#step("gpu-glow", 5)

== Rings

Now for the water. `sin` goes up and down as its number grows. Give it the distance, and you get rings:

#step("gpu-rings", 5, 6)

`sin` gives numbers from −1 to 1. The next line turns them into light from 0 to 0.8. A bigger number than 30
makes more rings.

Real ripples fade as they spread. `exp(-1.5 * d)` is 1 in the middle and gets smaller further out:

#step("gpu-fade", 6, 7)

== Make it move

`f.time` is the number of seconds since the start. Take some of it away inside `sin`, and the rings
travel outwards:

#step("gpu-move", 5)

Save it, and you have ripples. A shader that uses `f.time` moves by itself, 30 times a second. Swan runs only the
shader again, not your `draw`, and it stops while the window is hidden. Change the `-` before `5.0` to a `+`, and they run
inwards.

== When something is wrong

Mistakes in a shader are found when it is built, just like mistakes in C. Write `f.tme` instead of
`f.time`, and save. The message shows in the window, over the last version that worked. The terminal has a bit
more:

```console
error[E30027]: member not found
 --> pond.c:6:45
  |
6 | float wave = sin(30.0 * d - 5.0 * f.tme);
  |                                     ^^^ 'tme' is not a member of 'SwanFragment'.
```

If you use clang-format, put `// clang-format off` above the shader and `// clang-format on` below it. It
takes Slang for C. The `.clang-format` that `swan init` writes tells it to leave shaders alone, but it still
joins up a function that is a single statement.

== Things to try

Before the pond gets bigger, here are three more things to try in it. Keep a copy of yours, to come back to.

`f.theme.bands` goes round and round through the theme's colors. It is good for stripes and patterns:

#step("gpu-bands", 6)

`frac` keeps only what is after the decimal point. So 0.3, 1.3 and 2.3 all become 0.3, and one spot becomes many:

#step("gpu-grid", 4)

A loop adds several things together. Here are three stones in the pond, and the ripples cross:

#step("gpu-rain", 5)

== What you can use

`SwanFragment` is what Swan tells the shader about its pixel. This is all of it:

#columns-of(
  (auto, auto, auto),
  [`f.uv`], [`float2`], [where the pixel is: 0,~0 top left, 1,~1 bottom right],
  [`f.at`], [`float2`], [from the middle: −1 at the top, 1 at the bottom],
  [`f.size`], [`float2`], [how big the drawing is, in the screen's own pixels],
  [`f.time`], [`float`], [seconds since the app started],
  [`f.theme`], [`SwanTheme`], [every color in the theme, and `glow` and `bands`],
  [`f.primary`, `f.accent`], [`float3`], [short for `f.theme.primary` and `f.theme.accent`],
  [`f.light`, `f.tint`], [`float`], [only for particles, as in `showcase/sparks.c`],
)

Swan has some functions for colors too:

#columns-of(
  (auto, auto),
  [`mixOKLab(a, b, t)`], [mixes two colors without going gray],
  [`lighten(c, 0.1)`, `darken(c, 0.1)`], [a lighter or darker color],
  [`saturateColor(c, 0.1)`], [a stronger color],
  [`toOKLab`, `fromOKLab`, `toOKLCH`, `fromOKLCH`], [for doing your own math on colors],
)

The rest comes from Slang (#link("https://shader-slang.org")). It has a
#link("https://docs.shader-slang.org/en/latest/external/slang/docs/user-guide/")[guide to the language] and a
#link("https://docs.shader-slang.org/en/latest/external/core-module-reference/")[list of every function]. You will use
these the most:

#columns-of(
  (auto, auto),
  [`length(p)`, `distance(a, b)`], [how far from 0,~0, or between two points],
  [`sin(x)`, `cos(x)`], [up and down, from −1 to 1],
  [`smoothstep(a, b, x)`], [from 0 to 1 as `x` goes from `a` to `b`],
  [`saturate(x)`], [keeps a number between 0 and 1],
  [`frac(x)`, `floor(x)`], [the part after the decimal point, and before it],
  [`lerp(a, b, t)`], [mixes two numbers],
)

#pagebreak(weak: true)
== Drop a stone

Real ripples start with a splash. In the finished pond, each click drops a stone, and its ripples spread and die out.

The shader runs on the GPU, so it can't see your variables. To tell it where the stone fell, put that in a struct and
send it. Replace the whole file with this:

#listing("tutorial/src/pond.c", "pond")

#shot("pond", 960, scale: 0.24)[`pond.c` just after a click]

Click on the water a few times, in different places. Here is how it works:

- *The struct* goes to `sw_shader` after the shader's name, and `main` takes it as
  `pond s`. It has to be in the same file as the shader. It can hold `float`, `int` and
  `uint32_t`, and arrays of them.
- *A click* puts a stone where the mouse is, and keeps the time it fell. `sw_s.pointer` gives the
  mouse in pixels from the top left. The next two lines turn that into the shader's numbers, with 0,~0 in the middle.
  `sw_time` is the same clock as `f.time`. That is all your code does. The shader works out the rest.
- *`age`* is how many seconds ago the stone fell.
- *`edge`* is how far the pixel is from the ring. The ring starts at the stone and grows, 0.4 every second.
- *`fade`* keeps the light close to the ring, and lets it die out as the stone gets older.

At the start, the stone fell 9 seconds ago, so its ripples are long gone and the water is calm. There is only one
stone, so a new click takes over from the last.

Make it your own: change 0.4 to make the ripples faster or slower, 6.0 to make them narrower or wider, and 0.5 to
make them last longer.

== Your theme comes along

Press the Theme button, and the water changes with the rest of the app. The shader never names a color of its own, only
the theme's:

#gallery(
  columns: 4,
  88pt,
  ("step-gpu-fade", "dark"),
  ("step-gpu-fade-2", "light"),
  ("step-gpu-fade-3", "synthwave"),
  ("step-gpu-fade-4", "gruvbox"),
)

On a light theme `glow` goes from light to dark, so it still stands out.

== Good to know

- *It is part of the layout.* Give a shader a size, put it in a card, or scroll it, as you would with a label.
  `sw_s.rounded.xl` rounds its corners.
  Without a size it is 300 wide and 150 high, like a canvas in a browser, and stretches to the width of its block.
  An app can have several, each with its own name.
- *You can put controls over it.* Lay a div on top with `sw_s.absolute`, as in Section~#num(<sec:layers>), and put your
  buttons and labels in that. When the shader moves, give the div `sw_s.cache` too, so that it isn't painted again for
  every frame (Chapter~#num(<chap:caching>)). `sparks.c` in the showcase does that.
- *It can have its own file.* Move the Slang code to `pond.slang`, and in the C file write this instead: \
  `SW_SHADER_FILE(pond, "pond.slang");` \
  It still ends up inside your app.
- *People who run your app need Vulkan to see it.* They don't need the tools, only the driver. Without one,
  the app prints a message and runs without its shaders. What is behind a shader shows in its place, so give it a
  background, such as `sw_s.bg.base_200`, if it would leave a hole.
- *It can be optional.* If people should be able to build your app without `slangc`, put `swan-shaders: optional` in a
  comment in its C file. Where a tool is missing, `swan build` then leaves the shaders out and says so.
  `swan-themes.c` in the showcase does that.
- *Standalone projects need one more thing.* Make them with `swan init --project --gpu`, and
  see Appendix~#num(<app:project>).

== Where to go from here

The showcase in Swan's source has bigger ones. Run them with `--watch` and change a line:

```console
$ cd showcase
$ ../cli/swan run shaders --watch
```

- `shaders` is a page with six small ones, each about as long as the pond.
- `fractal` is a Mandelbrot set that you can zoom into.
- `sparks` moves 60,000 particles with `SW_SHADER_PARTICLES`, which keeps them on the GPU.
- `nebula` shows every process on your computer as an orb.

The comments above `SW_SHADER` in `swan.h` have the rest.

= Installing your app <chap:install>

`swan run` is for working on an app. When it is ready for everyday use, install it:

```console
$ swan install add blink
installed ~/.local/bin/blink (220 KB)
added ~/.local/share/applications/swan-blink.desktop to the app menu
To start it with your session, add it to your compositor's config. For Hyprland:
  exec-once = blink
```

`swan install add` builds an optimized, stripped release and copies it to
`~/.local/bin`. It also installs an icon and adds an entry to your app menu, so the
app shows up in your launcher. If `~/.local/bin` is not on your `PATH`, it warns
you and prints the line to add to your shell's config.

After a change, `swan install update blink` replaces the app, its icon and its entry. It is the same as
`add`, except that the app must be installed already, so a typing mistake can't install a second one. The app's
settings stay as they are.

Each installed app is three files, all in your home folder:

/ The app: `~/.local/bin/NAME`
/ The icon: `~/.local/share/icons/hicolor/scalable/apps/swan-NAME.svg`
/ The menu entry: `~/.local/share/applications/swan-NAME.desktop`

An app that docks (Chapter~#num(<chap:docks>)), such as a bar or a clock in a corner, isn't something to open from a menu. It gets an
entry as well, for taskbars, but one that menus don't show.

== Installing under another name

`-o` sets the installed name. The app, its icon, its menu entry and its settings all use it:

```console
$ swan install add dashboard -o panel
```

== Listing and removing apps

`swan install ls` lists the apps that `swan install add` put there, with their installed name,
their title in the menu and where the app is. It goes by the menu entries that `add` wrote, and marks an app
that docks with `(dock)`:

```console
$ swan install ls
blink            blink                ~/.local/bin/blink
panel            dashboard            ~/.local/bin/panel
```

`swan install rm` removes an app with its icon and menu entry. It deletes only the three files that
`swan install add` wrote, and it fails if none of them is there. If the app saved settings
(Chapter~#num(<chap:settings>)), it keeps them and says where they are, so they are back if you install the
app again. Add `--purge` to delete them too.

```console
$ swan install rm panel
removed ~/.local/bin/panel
removed ~/.local/share/icons/hicolor/scalable/apps/swan-panel.svg
removed ~/.local/share/applications/swan-panel.desktop
```

== The icon

Put `NAME.svg` next to `NAME.c`, and `swan install add` uses it. Without one, the app gets
swan's origami swan. A few things are worth knowing:

- *SVG only.* The icon is installed as a scalable icon, so the launcher can draw it at any
  size. A PNG next to the source is ignored.
- *Named after the installed app.* With `-o panel`, swan looks for `panel.svg`,
  not the source's name.
- *Keep it simple.* Menus draw icons small. Use a square `viewBox` and simple filled
  shapes, with no text, images or filters.
- *The app does not draw it.* The icon is for the app menu. Swan does not put it on the
  window.
- *The title comes from `.name`.* Swan reads `.name = "..."` from the source for
  the menu title, so keep it on its own line in `sw_app`. Without it, the menu shows
  the installed name.
- *Taskbars find it by `.name`.* Swan sets the window's Wayland `app_id` to
  `.name`, or to the installed name without one. The menu entry has the same text as its
  `StartupWMClass`, so a dock or taskbar can match the running window to your icon. If your icon
  theme has an icon with that very name, such as `battery`, Waybar shows the theme's instead.
  Apps installed before Swan wrote this line need `swan install add` again.
- *Launchers cache icons.* If the menu still shows an old icon after you replace it,
  restart the launcher.

#listing("tutorial/src/clock.svg", name: "clock.svg", lang: "xml", "clock-svg")

#shot("icons", 480, scale: 0.6)[The default origami swan, and `clock.svg` from Listing~#num(<lst:clock-svg>)]

== Starting with your session

To start an app when you log in, for a panel or a clock, add it to your compositor's config. In
Hyprland, that is `exec-once = NAME`. Other compositors have a similar setting.

= Next steps

- Keep Appendix~#num(<app:field-guide>) at hand. It is the Field Guide, with all the basics on one page.
- Look things up in Appendix~#num(<app:reference>), which has a line on every function and type.
  `swan agent docs` says more about each, and searches: `swan agent docs save preferences`. It is as good for people
  as for agents.
- Read and run the examples, which put everything in this book together:
  #link("https://github.com/osigurdson/swan/tree/main/examples"). Start with `blink`,
  `battery`, `cpu`, `dashboard`, `monitor` or `search`.
- Draw something with the GPU. Chapter~#num(<chap:shaders>) starts with one line.
- Make a control of your own. Appendix~#num(<app:controls>) shows how.
- Build release binaries with `swan build`. The linker drops
  components you do not use.
- Because each app is a single C file with a small, regular API, agents are good at writing them.
  Start one in a folder made with `swan init`, and ask for the panel you want.

#heading(level: 2, numbering: none)[How much memory does a small app use?]

A file size tells you how much space an executable takes on disk. On one
Linux build most of the release examples ranged from 204 to 266 KiB.
The running app also needs space for its data, libraries and pixels.

In a headless Sway session, `blink` used about 390 KiB of private memory.
About 144 KiB was heap and 12 KiB was private to the keyboard library,
`libxkbcommon`. Swan links that library at startup and requests keyboard
events when the first text field appears.

The window also uses shared pixel buffers. Each takes four bytes per pixel
at the rendered size. A 400 by 80 window at normal scale needs 125 KiB per
buffer. Doubling the scale doubles both dimensions and quadruples that cost.
Swan can have two buffers in use.

#lead[To measure your own app on Linux, start a release build and inspect its
memory while it runs.]

```console
$ ./blink &
$ pid=$!
$ grep -E '^(Rss|Pss|Private_Clean|Private_Dirty):' /proc/$pid/smaps_rollup
```

Add the two private values for the pages currently unique to the process.
RSS counts shared pages in full. PSS divides them among the processes using
them. A buffer can move between private and shared accounting as the
compositor maps or releases it, so compare apps at the same size and scale.

#show: appendices

= Layout Reference <app:layout>

== Units

Width, height, limits on them, padding, gaps and insets use Tailwind 4 units of 4 px each. `sw_s.p(2)` adds 8 px and
`sw_s.w(20)` is 80 px. Append `_px` to any of them for pixels: `sw_s.w_px(70)` is
70 px.

Only styles count in units. Everywhere else, such as `.width` in `sw_app` and the sizes you give `sw_space`, a number
is in pixels.

== Vocabulary

#columns-of(
  (auto, 1fr),
  heads: ([Style, after `sw_s.`], [Meaning]),
  breakable: true,
  [`flex_col`, `flex_row`], [stack children (the default), or put them side by side],
  [`grid_cols(n)`], [`n` equal columns, filled line by line],
  [`col_span(n)`, `row_span(n)`], [on a child of a grid: cover `n` columns or lines],
  [`flex_wrap`], [with `flex_row`: go on to another line when one is full],
  [`w(n)`, `h(n)`], [fixed size],
  [`w_full`, `h_full`], [as big as the parent allows],
  [`min_w(n)`, `max_w(n)`], [limits on the width, whatever else sets it; `min_w` wins, and replaces what the contents need, so `min_w(0)` lets a `flex_1` div be narrower than they are],
  [`min_h(n)`, `max_h(n)`], [the same for the height],
  [`p(n)`, `px(n)`, `py(n)`], [padding: all sides, left and right, top and bottom],
  [`gap(n)`], [space between children (8 px by default)],
  [`grow(n)`], [take a share of the spare room, in proportion to `n`],
  [`flex_1`], [grow from zero, so siblings get equal sizes, but never smaller than the contents],
  [`justify.`], [along the direction: `start`, `center`, `end`, `between`],
  [`items.`], [across it: `start`, `center`, `end`, `stretch`, or in a row, `baseline`],
  [`overflow_y_auto`], [scroll when the children don't fit],
  [`absolute`], [lay it over its div, taking no room; see Section~#num(<sec:layers>)],
  [`inset(n)`, `top(n)`, ...], [how far an absolute one is from its div's edges: all, or `top`, `right`, `bottom`, `left`],
  [`rounded.`], [corners: `none`, `xs` to `_4xl`, `full`, `px(n)`],
  [`rounded_l.`, ...], [only the corners on one side: `rounded_l`, `rounded_r`, `rounded_t`, `rounded_b`; not for buttons and other controls],
  [`text.`], [size, `xs` to `_9xl`; `left`, `center`, `right`; or a color role],
  [`scroll_into_view(on)`], [scroll the list to this item when `on` turns true],
  [`truncate`], [keep a label on one line, ending with an ellipsis when it doesn't fit],
  [`whitespace_nowrap`], [keep a label on one line, at its full width],
  [`text.fit`], [keep a label on one line, in smaller text when it doesn't fit],
  [`title(text)`], [what a widget is for, shown while the mouse is on it],
  [`invisible(on)`], [hide a widget or a div, but keep its place],
  [`bg.`], [background, by color role],
  [`bg_opacity(percent)`], [how solid that background is],
  [`hover.bg.`, `hover.text.`], [colors while the mouse is on it; see Section~#num(<sec:hover>)],
  [`cache(version)`], [reuse the pixels until the version changes; see the caching chapter],
)

`SW_STYLE(...)` bundles styles under one name; see Section~#num(<sec:bundles>). `sw_spacer(ui)`
is an empty child that takes the spare room in its row or column. `.style` in `sw_app` has
styles for the window itself; see Section~#num(<sec:windowstyle>).

== Coming from Tailwind <sec:tailwind>

A style has the same name as its Tailwind class, with a dot or an underscore where Tailwind has a
dash, and it means the same thing:

#columns-of(
  (auto, auto),
  heads: ([Tailwind], [Swan]),
  breakable: true,
  [`flex flex-col`], [nothing: it is the default],
  [`flex flex-row`], [`sw_s.flex_row`],
  [`grid grid-cols-3`], [`sw_s.grid_cols(3)`],
  [`p-2`, `w-[70px]`], [`sw_s.p(2)`, `sw_s.w_px(70)`],
  [`items-center`, `justify-between`], [`sw_s.items.center`, `sw_s.justify.between`],
  [`flex-1`, `grow`], [`sw_s.flex_1`, `sw_s.grow(1)`],
  [`text-lg`, `font-bold`], [`sw_s.text.lg`, `sw_s.font.bold`],
  [`text-2xl`], [`sw_s.text._2xl`, since a C name can't start with a digit],
  [`bg-base-200`, `text-primary`], [`sw_s.bg.base_200`, `sw_s.text.primary`],
  [`min-w-10`, `max-w-[80px]`], [`sw_s.min_w(10)`, `sw_s.max_w_px(80)`],
  [`rounded-l-xl`], [`sw_s.rounded_l.xl`],
  [`hover:bg-primary`], [`sw_s.hover.bg.primary`],
  [`overflow-y-auto`], [`sw_s.overflow_y_auto`],
  [`absolute inset-0`], [`sw_s.absolute`, `sw_s.inset(0)`],
  [`bg-base-100/50`], [`sw_s.bg.base_100`, `sw_s.bg_opacity(50)`],
  [`truncate`], [`sw_s.truncate`, on a label],
  [`sm:flex-row`], [`sw_sm(ui) ? sw_s.flex_row : sw_s.flex_col`],
)

There are two small differences to remember compared to HTML. A `sw_div` is always a flex or
grid container, so you never write `flex` itself. And a `sw_div` starts with an 8 px gap
between its children, where an HTML div starts with none.

== Window sizes

#columns-of(
  (auto, auto),
  heads: ([Call], [True when the window is]),
  [`sw_xs(ui)`], [at least 480 px wide],
  [`sw_sm(ui)`], [at least 640 px wide],
  [`sw_md(ui)`], [at least 768 px wide],
  [`sw_lg(ui)`], [at least 1024 px wide],
  [`sw_tiny(ui)`], [under 256 px wide or 180 px tall],
)

`sw_window_rect(ui)` is the window itself, and `sw_div_rect(ui)` the room in the div around the
call, as it was in the last frame.

If `sw_app` leaves out the width or height, Swan sizes the window to fit its content. A side
chosen that way never counts as tiny. While Swan measures the content, the window counts as narrow.

== Sizing and stretching

A container with no size takes what its children need. Give it a size, `sw_s.w_full` or
`sw_s.grow` in its own parent, and it has room to share. A container only has spare room when
it is bigger than its contents.

Children stretch across by default: in a row, to the row's height, and in a column, to its width.
Fixed-size children, such as bars, graphs and custom drawings, keep their own size. Use
`sw_s.items.center` to line up a row of mixed heights, such as a label next to a button. When text
of different sizes is side by side, `sw_s.items.baseline` looks better: it all stands on one line.

== Scrolling

`sw_s.overflow_y_auto` scrolls a column or a grid when its children overflow. Give the column a height,
or `sw_s.flex_1` inside a bounded column. A scrolling div without either shrinks to the
room its parent has. The wheel and touchpad scroll the column under the
pointer. Drag the thumb, or click the track to page. The scroll offset follows the column's identity,
so change its `sw_key` to start it at the top again.

== Blocks and early return

`sw_div`, `sw_key` and `sw_clip` run the block once, in the same spirit as `list_for_each`
in Wayland and kernel code. If you leave the block early with `return`, `break` or
`goto`, close the container first, or the close is skipped:

```c
sw_div(ui) {
    if (!data) {
        sw_div_end(ui);
        return;
    }
    ...
}
```

#lead[If a div is still open when `draw` ends, swan stops.]

#shot("layout-early", 960, scale: 0.3)[`layout-early.c`: the row ends after its label when it is empty]

= Custom Controls <app:controls>

When Swan has nothing that fits, make your own. This appendix starts with a function and ends with a control that
works just like `sw_btn`. Some of the examples are small versions of controls that Swan already has, so that
you can see how those are made.

They use this struct:

```c
struct counter {
    int clicks;
    bool open;
    int volume;
    int bass;
    float x, y;
};

/* ...and in main: */
struct counter counter = {
    .volume = 40,
    .bass = 70,
    .x = 0.3,
    .y = 0.6,
};
```

== A control made of controls

The easiest kind is a function that uses other controls. This one puts a bar between two buttons:

#step("act-stepper")

`int *value` means "where the number is kept", which is what `&c->volume` gives it.
`*value` is the number that is there.

Now it works like any other control, and you can use it as often as you like. Each one changes its own
number:

#step("act-two", 5, 7)

== Clicking on anything

Buttons aren't the only things you can click. Add `sw_s.pointer` to anything, and Swan tells you
what the mouse is doing to it. Here that is a whole card:

#step("act-card", 3, 5, with-next: true)

#after("act-card-2")[
  Click it, and it changes color.
]

`card` is a small struct that Swan fills in. You give it a name, pass its address, and read it
afterwards.

It knows more than `clicked`. A right click is one more `if`:

#step("act-right")

These are the parts you'll use most:

#columns-of(
  (auto, auto),
  [`over`], [the mouse is on it],
  [`down`], [the left button is held on it],
  [`clicked`, `double_clicked`], [the left button],
  [`right_clicked`, `middle_clicked`], [the other buttons],
  [`wheel_y`], [how far the wheel turned; down is positive],
  [`shift`, `ctrl`, `alt`], [these keys were held],
  [`x`, `y`], [where the mouse is, from its top left],
)

== Drawing a control you can drag

That is all you need to make a slider of your own. `sw_space` sets aside some room, and
`sw_fill` draws in it:

#step("act-bars", 5, 8)

While the mouse is down, `p.x` says how far along it is, and that becomes the value. A drag can go past
either end, so the next two lines keep the value between 0 and 100.

It returns true when the value changed, just as `sw_btn` returns true when it was clicked. So you use
it in the same way:

#step("act-bars-use", 6, 7)

That is the whole pattern. A control shows a value, changes it when someone uses it, and tells you that it
did.

== A pad with two values

A slider goes one way. A pad goes both ways, so it has two values, `x` and `y`. Here they go
from 0 to 1, with 0,~0 at the lower left, as on a graph:

#step("act-pad", 15, 16)

There are three new ideas in it:

- `sw_space` takes styles, so it can draw the background. You only draw the dot.
- The dot is 16 wide, so it has 16 less than the pad's width to move in. That is `across`, and
  `down` is the same for the height. `unit` keeps the result between 0 and 1 when a drag goes
  past the edge.
- The mouse and `sw_fill` measure `y` from the top. `1 -` turns it over, once on
  the way in and once on the way out.

Now use it, and show the numbers:

#step("act-pad-use", 6, 7)

`x` and `y` are fractions, not pixels, so the dot keeps its place when the pad gets bigger.

== Letting your control take styles

You can write `sw_btn(ui, "Save")` or `sw_btn(ui, "Save", sw_s.primary, sw_s.lg)`. For
your own control to work like that, change two things. Take a style and pass it to `sw_space`, last,
so that it wins over your own:

```c
static void pad(sw_ui *ui, float *x, float *y, sw_style style) {
    ...
    sw_rect r = sw_space(ui, 220, 96, sw_s.pointer(&p),
                         sw_s.bg.base_300, sw_s.rounded.lg, style);
```

Then add this below the function:

```c
#define pad(ui, x, y, ...) pad(ui, x, y, SW_STYLE(__VA_ARGS__))
```

C has no optional arguments, and this line makes up for it. The `...` stands for everything after
`y`, even if that is nothing, and `SW_STYLE` packs it into one style. Now both of these work:

#step("act-pad-looks", 6, 7)

== Lines and rings

`sw_fill` draws rectangles, and circles when the corners are round enough. For the rest there are
`sw_line` and `sw_arc`:

#step("act-gauge", 5, 6)

A line goes from one point to another. An arc is part of a ring that fits in the rectangle. It goes clockwise
from the top, and 1 is all the way round. The number before the color, or before the two ends of the arc, is how
thick it is.

For other shapes, `sw_path` takes a path from an SVG file, the part after `d=`. That is how the icons
are drawn.

== Remembering something

A control can keep something for itself with `sw_state`, as in Section~#num(<sec:state>):

#step("act-tally", 3)

Each `tally` has its own count, and whoever uses it doesn't have to know.

When you draw a control with `sw_space`, call `sw_state` right after it. The state then belongs to that space, so it stays
with it when something above comes or goes. Call `sw_space_end` when you are done drawing, so that a `sw_state`
after your control isn't taken for a part of it. `sw_range` does this to keep how far from its middle you caught
the handle.

== What Swan's own controls are made of

`sw_btn`, `sw_range`, `sw_tabs` and the others are built this way too. They use nothing that
your app can't. You can read them in `src/components/` in Swan's source, and copy one as a start. They use
a few more calls that you may want later:

#columns-of(
  (auto, auto),
  [`sw_look_of(ui, style)`], [the color, size and so on that were asked for],
  [`sw_s.press(&p)`], [only presses and drags; other clicks go to what is behind],
  [`sw_text_in(ui, r, text, ...)`], [text in the middle of a rectangle],
  [`sw_mix(a, b, 0.2)`], [a color with some of another, for a hover],
  [`sw_fill_argb`, `sw_text_argb`], [draw in a color that no theme has],
)

The comments in `swan.h` explain each call.

== Exact pixels: sw\_custom

A pixel in `sw_space` can be several on a high-resolution screen. A graph may want every one of them, and
`sw_custom` is for that. Fill in a `sw_drawing`: a natural size, a
paint callback, and optionally some bytes of data that swan copies immediately (so a local variable
is fine). After layout, swan calls your callback with the final size, in _physical_ pixels. The
callback should have no side effects, because swan may skip or repeat it.

#lead[The next program has one of each: a pill that fills like a gauge, drawn with `sw_space`, and
a marker bar that stretches the full width, drawn with `sw_custom`.]

#listing("tutorial/src/pill.c", "pill")

#shot("pill", 780)[`pill.c`]

Notice the clip. Everything drawn in a `sw_clip` block appears only inside its rounded
rectangle, which is how the rectangular level fill gets its pill-shaped
ends for free.

= Swan Sys Reference <app:system>

Swan Sys is the optional part of swan that reads Linux. You never need it: a callback can read
anything with ordinary C, as the clock in Chapter~#num(<chap:system>) does. The readers save you
parsing `/proc` and `/sys` for common values. They are in `swan.h` too, with names that start with `sw_sys_`, and every
reader but the volume is synchronous: the call finishes before it returns and fills a struct you own. The readers
are optional. An app that calls only some of them
gets only those.

== Rules for every reader

Zero-initialize each struct and keep it between calls. Readers that compare two samples, such as CPU,
rates and processes, report `ready` or a similar flag and say nothing until a second reading exists.
Check the return value before you use a reading. A missing battery or sensor is normal.

== The readers

#columns-of(
  (auto, 1fr),
  heads: ([Reader], [What it fills, and what to know]),
  breakable: true,
  [`sw_sys_read_cpu(&cpu)`], [Busy and total counters, and `percent`. `ready` after two reads.],
  [`sw_sys_read_cores(cores, n)`], [One entry per logical CPU, in the same format. Call with `NULL, 0` to get the count.],
  [`sw_sys_read_memory(&mem)`], [RAM and swap in KiB. `percent` is RAM in use.],
  [`sw_sys_read_disk(&disk, path)`], [Bytes for the filesystem at `path`. Remote mounts can block.],
  [`sw_sys_read_disk_io(&io, "nvme0n1")`], [Read and write rates in bytes per second, for one block device.],
  [`sw_sys_read_network(&net, "eth0")`], [Receive and transmit rates in bytes per second, for one interface.],
  [`sw_sys_default_interface(name, size)`], [The interface that the internet is reached through, such as `wlan0`. False when offline.],
  [`sw_sys_read_wifi(&wifi, "wlan0")`], [The network's name, and the signal in dBm.],
  [`sw_sys_find_cpu_temperature(path, size)`], [The path of the CPU's sensor, for the next reader. Look once, in `start`.],
  [`sw_sys_read_temperature(&c, path)`], [Converts a millidegree sensor file, such as `/sys/class/hwmon/hwmon2/temp1_input`, to degrees Celsius.],
  [`sw_sys_read_battery(&b)`], [The first system battery: `percent` (-1 if unknown), `charging`, `full`, `plugged`, `watts`, and `minutes` until it is empty or full.],
  [`sw_sys_read_brightness(&percent)`], [The brightness of a laptop's screen. `sw_sys_set_brightness(50)` changes it.],
  [`sw_sys_read_volume(&volume)`], [The volume, and whether the sound is muted. See below.],
  [`sw_sys_read_host(&h)`], [Host name and kernel release.],
  [`sw_sys_read_uptime(&u)`], [Seconds since boot, the CPU count and load averages over 1, 5 and 15 minutes.],
  [`sw_sys_read_processes(&table)`], [CPU and resident memory (RSS) for every process. False if the scan was incomplete.],
  [`sw_sys_read_pss(&process)`], [Proportional memory for one process. Expensive, so spread calls over time.],
  [`sw_sys_free_processes(&table)`], [Frees the table. Call it when the app exits.],
)

== Rates and devices

Keep one struct per device. A rate needs two samples from the same device, measured with monotonic time.
If the name changes or a counter goes down, the reader starts again and `ready` goes false.

== Volume

PulseAudio and PipeWire tell Swan Sys when the volume changes, so there is nothing to ask for on a timer.
`sw_sys_open_volume` returns a descriptor for `sw_io_read`, which has something to read after
each change. The callback then calls `sw_sys_read_volume`. `swan agent docs sw_sys_open_volume` has
the code. `sw_sys_set_volume` and `sw_sys_set_muted` change it.

This uses a library called libpulse, and setting the brightness uses libsystemd. Both are loaded when they are first
needed, so there is nothing to add to a build, and an app also runs where they are missing.

== Processes

`sw_sys_read_processes` skips processes that have vanished or that you cannot read. The table
is valid until the next read or free, so you can sort it, but do not copy a live table. PSS divides shared
pages among the processes that use them. It costs more to collect, so the process monitor in
`showcase/processes.c` spreads `sw_sys_read_pss` calls across samples, and reuses the table
between scans.

== Keeping the window responsive

Swan runs callbacks on the UI thread, so a slow read can delay a click. Network mounts, disk scans and
the process list are the usual suspects. Run those on a worker thread, and copy the latest finished
snapshot into your state from a callback. For a pipe, a socket or a slow file, `sw_io_read` does
the waiting for you.

== What gets linked

An unused reader adds no code to your binary. To check, build a debug copy with `swan build --debug`
and list the system functions in the binary with `nm --defined-only` and a grep for
`sw_sys_`. If you compile `swan.c` in a build of your own, use `-ffunction-sections` and
`-fdata-sections` when compiling it, and `-Wl,--gc-sections` when linking, which is what leaves them out. Swan's build
tools already do.

== How much it adds

A stripped release binary that calls every function in Swan Sys is about 21 KiB bigger than the same app without
them. Most readers add about 1 KB of code each, and the volume the most. Its file size can barely
move, because the linker pads sections to page boundaries, so compare the section sizes if the
difference matters. These figures come from test programs compiled the way `swan build`
compiles them.

= Standalone projects <app:project>

`swan init --project` makes a folder that builds with plain `make`. It copies the library
into the folder as `swan.c`, `swan.h` and `swan-icons.h`, the way SQLite ships `sqlite3.c`, and writes a
Makefile.

```console
$ swan init myapp --project
created in ~/myapp: .swan-version main.c AGENTS.md .clang-format .gitignore swan.h swan.c swan-icons.h Makefile .clang-format-ignore compile_flags.txt .git/
$ cd myapp
$ make myapp && ./myapp
```

== When to use it

- *Sharing your app.* Push the folder to GitHub, and anyone can clone it and run
  `make`. They need a C compiler, `make`, `pkg-config`, `libwayland-client` and
  `libxkbcommon`, but not the `swan` command.
- *Pinning the library.* The copy of `swan.c` is the version your project builds
  with. Updating it is a step you choose.
- *Packaging and CI.* A plain Makefile with an `install` target is what build
  servers and packagers expect.
- *Your own build.* The Makefile is yours to change.

A plain `swan init` folder is simpler when you build only for yourself and have the `swan`
command installed.

== What is in the folder

/ `swan.c`, `swan.h`: The library. `swan.c` is generated, so
  do not edit it. It carries the licence notices for swan and its font.
/ `swan-icons.h`: The icons. Without them in your apps, you can delete it.
/ `Makefile`: Builds the apps in `APPS`. Add a file to an app with
  `NAME_SOURCES`, and a `pkg-config` library with `NAME_PKGS`.
/ `main.c`: A starter app, added only when the folder has no apps yet. It builds an app
  named after the folder.
/ `compile_flags.txt`: Tells clangd how to compile, for completion in your editor.
/ `.clang-format`: Swan's code style, which the starter app is in. Change it as you like.
  A folder that has a style already, or is inside one that does, keeps it. `.clang-format-ignore`
  keeps clang-format away from the library.
/ `.gitignore`: Ignores `.build/` and the app executables.
/ `AGENTS.md`: A guide for coding agents, in its project version. See
  Appendix~#num(<app:agents>).
/ `swan-gpu/`: What shaders need to build, added with `--gpu`. People who build your project
  need Slang, Vulkan and Python 3 too. See Chapter~#num(<chap:shaders>).
/ `.git/`: A new repository with no commits. Swan skips it with `--no-git`, inside an
  existing repository, or when git is not installed.

== Building without swan

/ `make`: Builds every app, optimized and stripped.
/ `make NAME`: Builds one app.
/ `make DEBUG=1`: Builds with AddressSanitizer and UBSan.
/ `make install`: Copies the apps to `BINDIR`, which is `~/.local/bin`
  by default. Unlike `swan install add`, it adds no icon or menu entry.

The result is the same as with `swan build`: the starter app is about 220 KB either way. For a
screenshot without Wayland, run the app with `SWAN_SHOT` set, as in
`SWAN_SHOT=shot.png ./myapp`. If you do have the `swan` command, it sees the folder's own
`swan.c` and builds with it.

== Only the library

To use Swan in a project that has a build already, you need only `swan.c` and `swan.h`, and `swan-icons.h` for icons. They
are in the folder that `swan path` prints, and each release has them as `swan-VERSION-amalgamation.tar.gz`. No special flags
are needed:

```console
$ cc -O2 -o myapp main.c swan.c -lwayland-client -lxkbcommon -lm
```

Compiling `swan.c` takes some seconds, so a build of your own should do that once, and link the result. The comment at the
top of it has the flags that keep the app small.

== Updating the library

Running `swan init --project` again only fills in what is missing. It keeps your `swan.c`,
headers and Makefile. To update the library, run `swan init --update`. It replaces `swan.c`, the headers and
the shader files, but not the Makefile. If git doesn't have the old ones, it keeps them, as `swan.c.old`
and so on.

= What Swan needs <app:needs>

A finished app is one file. Swan, its font and everything else of its own are inside. What it takes from the
computer it runs on is this:

- *A Wayland desktop*, such as GNOME, KDE Plasma, Sway or Hyprland.
- *Linux 5.11 or later*, from 2021, with io\_uring allowed (Section~#num(<sec:uring>)).
- *Three libraries*: the C library glibc, `libwayland-client` and `libxkbcommon`. The desktop itself uses them, so they
  are already there.

That is what this book means by a modern Linux Wayland desktop. To build apps you need a little more.

== The whole list

The last three columns say whether it is part of the desktop you get by default: Ubuntu 24.04, Fedora
Workstation 45, and on Arch, which has no default, what GNOME and Plasma bring along.

#columns-of(
  (1fr, auto, auto, auto, auto, auto),
  heads: ([], [Build], [Run], [Arch], [Ubuntu], [Fedora]),
  [*Every app*], [], [], [], [], [],
  [glibc], [✓], [✓], [yes], [yes], [yes],
  [`libwayland-client`], [✓], [✓], [yes], [yes], [yes],
  [`libxkbcommon`], [✓], [✓], [yes], [yes], [yes],
  [The headers of those two], [✓], [], [yes], [no], [no],
  [A C compiler], [✓], [], [no], [no], [no],
  [pkg-config], [✓], [], [no], [no], [yes],
  [*Volume and brightness*], [], [], [], [], [],
  [`libpulse`, for the volume], [], [✓], [yes], [yes], [yes],
  [`libsystemd`, to set the brightness], [], [✓], [yes], [yes], [yes],
  [*Shaders*], [], [], [], [], [],
  [The Vulkan loader, `libvulkan`], [], [✓], [yes], [yes], [yes],
  [A Vulkan driver for the GPU], [], [✓], [no], [yes], [yes],
  [The Vulkan headers], [✓], [], [no], [no], [no],
  [`slangc`, the shader compiler], [✓], [], [no], [no], [no],
  [Python 3], [✓], [], [yes], [yes], [yes],
)

On Arch the headers come with the libraries. An app loads `libpulse`, `libsystemd` and `libvulkan` when it first
needs them, so it also runs where they are missing.

== Installing what is missing

`swan doctor` checks the list and gives you the command. For apps without shaders it comes down to this:

```console
Arch:            sudo pacman -S --needed base-devel wayland libxkbcommon
Debian, Ubuntu:  sudo apt install build-essential pkg-config libwayland-dev libxkbcommon-dev
Fedora:          sudo dnf install gcc libasan libubsan pkgconf-pkg-config wayland-devel libxkbcommon-devel
```

== Checking the kernel

An app that can't use io\_uring stops at once and says so in the terminal. These two commands show why. The first gives
the version of the kernel, and the second whether io\_uring is allowed:

```console
$ uname -r
$ cat /proc/sys/kernel/io_uring_disabled
```

The version has to be 5.11 or later. The second command should say 0. A 1 means that only some users may use io\_uring,
and a 2 that nobody may, which is how some hardened systems are set up. Before Linux 6.6 there is no such file, and
nothing to turn off. Containers often block io\_uring in a way of their own, which doesn't show here.

== Giving your app to others

Copy the file, and it runs. There is one thing to know: an app needs a glibc at least as new as the parts of it that
it was built with. An app built on this month's Arch may not start on an Ubuntu from two years ago, while the other way
around is fine. So build on the oldest system you want to support. The processor has to be of the same kind too, such as
x86\_64. `ldd ./helloswan` lists the libraries that an app is linked to.

= The AGENTS.md file <app:agents>

`swan init` writes a file called `AGENTS.md` into the folder. Coding agents read a file by
that name for instructions about a project. Swan's version tells an agent how to look things up with
`swan agent docs`, how to build an app and check its result, such as rendering it with `swan agent shot` and
looking at the PNG, and the mistakes that are easy to make.

There are two versions. A folder made with `swan init` gets one that uses `swan run`,
`swan build` and `swan agent`. A `--project` folder gets one that uses `make`,
`NAME_SOURCES` and `SWAN_SHOT`, to match how that folder builds.

== Why agents do well with swan

- *A small vocabulary.* With few ways to do each thing, there are few wrong guesses.
- *It can look things up.* `swan agent docs` lists the topics, `swan agent docs input` the calls for text
  fields, and `swan agent docs sw_input` all about one. It reads the headers of the version that the
  project uses, so it is never out of date, and an agent reads only what the app needs.
- *Names it already knows.* Layout follows Tailwind and color follows DaisyUI, which
  agents have seen a great deal of. Names such as `sw_s.items.center`, `sw_s.gap(2)`
  and `sw_s.bg.base_200` mean what an agent expects them to mean.
- *It can check its work.* `swan agent check` says whether the app does what it should, and `swan agent shot` renders an app to a PNG without opening a
  window, at any size and after any input, so an agent can look at what it built and fix clipping or
  alignment before it hands the
  app back. In a `--project` folder, `make DEBUG=1` and then
  `SWAN_SHOT=shot.png ./NAME` do the same.
- *The compiler checks it.* Styles are C values, so a misspelled style or color is a
  build error, not a silent mistake.

== Keeping it up to date

Swan does not read `AGENTS.md`, so it has no effect on builds. To get the guide from a newer version of
swan, run `swan init --update`. If you have edited yours, it stays, and the new one is beside it in
`AGENTS.md.new`. Swan can tell by a line at the end of the file, so leave that there. `.clang-format`
works the same way.

== If you do not want it

Pass `--no-agents` to `swan init`. If you delete the file instead, it stays gone only until
the next `swan init`, which writes it again. Pass `--no-agents` each time you run
`swan init` in that folder.

#include "field-guide.typ"
#include "reference.typ"
