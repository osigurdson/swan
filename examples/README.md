# Learn Swan

Start with [counter.c](counter.c). Each file contains one complete app and uses
only the public Swan header and system headers. From this directory run
`../cli/swan run counter --watch` to see edits as you save them, or
`../cli/swan agent shot counter` to write a PNG without opening a window.

| Example | What to try |
| --- | --- |
| [counter](counter.c) | Increment the value and see how the Down button disables at zero. |
| [player](player.c) | Skip, like and pause songs. Icon buttons and sliders in a few rows. |
| [blink](blink.c) | Stop and start three lights driven by a clock on a timer. |
| [cards](cards.c) | Reveal a capital, grade your answer and restart the quiz. |
| [departures](departures.c) | Watch a route. Its key keeps the selection with the route as rows move. |
| [swatches](swatches.c) | Switch themes and compare six colour roles. |
| [search](search.c) | Type in a field, filter towns and press Enter to select a result. |
| [form](form.c) | Save too early to see the errors, then fill it in with Tab and Enter. |
| [list](list.c) | Add, tick, remove and filter tasks, in a list that scrolls. |
| [cpu](cpu.c) | Plot a rolling history from Linux CPU counters. |
| [packing](packing.c) | Keep a trip list in a fixed header and footer while scrolling the middle. |
| [controls](controls.c) | Drag a range, and build your own controls with `sw_s.pointer`: dragging, the wheel and every button. |
| [pictures](pictures.c) | View PNG, JPEG and SVG files, one of them inside the program, whole or filling the window. |
| [monitor](monitor.c) | Pause a live CPU and memory panel. |
| [battery](battery.c) | Pick a battery icon for the level, and draw a clock pill by hand. |
| [bar](bar.c) | A bar docked at the top of the screen: a CPU graph, a clock and a battery. Click the battery for its power. |
| [dashboard](dashboard.c) | Run a café queue. Filter orders, start brewing and serve drinks. |

[![Café order dashboard](../tests/golden/example-dashboard.png)](dashboard.c)

[![Rotating departure board](../docs/gallery/departures.png)](departures.c)
[![Theme picker](../docs/gallery/swatches.png)](swatches.c)

For larger apps, see the [showcase](../showcase/).
