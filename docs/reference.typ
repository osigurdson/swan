// Every public function and type, with a line for each, by area. make check compares it with the
// headers; see tests/reference.py.
#import "book-style.typ": columns-of, num

// What wraps in the first column is indented.
#let fns(..cells) = columns-of((47%, 1fr), breakable: true, ..cells.pos().enumerate().map(((i, cell)) =>
  if calc.even(i) { par(hanging-indent: 1.4em, cell) } else { cell }))

= API Reference <app:reference>

Every function and type in `swan.h` and `swan-system.h`, by what it is for. `swan agent docs NAME` says more about each.
`styles...` is any number of styles, or none.

== The app and its window

#fns(
  [`sw_app`], [what to run: `name`, `width`, `height`, `max_width`, `max_height`, `state`, `draw`, `start`, `step`, `steps_per_second`, `max_fps`, `theme`, `custom_theme`, `style`, `rules`],
  [`sw_run(app)`], [open the window, and run until it is closed; 0 if all went well],
  [`sw_ui`], [what `draw` gets, for everything that is drawn],
  [`sw_io`], [what `start` and callbacks get, for events],
  [`sw_rect`], [a rectangle: `x`, `y`, `w`, `h`, in logical pixels],
  [`sw_window_rect(ui)`], [the size of the window],
  [`sw_div_rect(ui)`], [the room in the div around the call, in the last frame],
  [`sw_xs(ui)`, `sw_sm(ui)`, `sw_md(ui)`, `sw_lg(ui)`], [is the window at least 480, 640, 768 or 1024 pixels wide?],
  [`sw_tiny(ui)`], [is it under 256 pixels wide or 180 tall?],
  [`sw_time(ui)`], [seconds since the first frame],
)

== Layout and state

#fns(
  [`sw_div(ui, styles...) { }`], [a container for what is in the block],
  [`sw_spacer(ui)`], [take the spare room, to push things apart],
  [`sw_key(ui, key) { }`], [tie what is in the block to an item of a list],
  [`sw_state(ui, type)`], [a pointer to state for this place in the window, which starts as zeros],
)

== Styles

#fns(
  [`sw_style`], [one style, or several in one],
  [`SW_STYLE(styles...)`], [several styles under one name],
)

All of these are members of `sw_s`. Those with a second name in `_px` take pixels, and the others units of 4 pixels.

// styles
#columns-of(
  (47%, 1fr),
  heads: ([Arranging a div], []),
  [`flex_col`, `flex_row`], [stack its children, which is the default, or put them side by side],
  [`flex_wrap`], [with `flex_row`: go on to another line when one is full],
  [`grid_cols(n)`], [`n` equal columns, filled row by row],
  [`col_span(n)`, `row_span(n)`], [on a child of a grid: cover `n` columns or rows],
  [`gap(n)`, `gap_px`], [space between children],
  [`justify.`], [along the direction: `start`, `center`, `end`, `between`],
  [`items.`], [across it: `start`, `center`, `end`, `stretch`, `baseline`],
  [`overflow_y_auto`], [scroll when the children don't fit],
  [`cache(version)`], [use the same pixels until the version changes; see Chapter~#num(<chap:caching>)],
)
#columns-of(
  (47%, 1fr),
  heads: ([Size and space], []),
  [`w(n)`, `h(n)`, `w_px`, `h_px`], [a fixed size],
  [`w_full`, `h_full`], [all that the parent has],
  [`w_auto`, `h_auto`], [for a `sw_space`: its own size is only what it holds, so it stretches as a div does],
  [`min_w(n)`, `max_w(n)`, `min_w_px`, `max_w_px`], [limits on the width; `min_w` wins, and replaces what the contents need],
  [`min_h(n)`, `max_h(n)`, `min_h_px`, `max_h_px`], [the same for the height],
  [`p(n)`, `px(n)`, `py(n)`, `p_px`, `px_px`, `py_px`], [padding: all round, left and right, top and bottom],
  [`grow(n)`], [a share of the spare room, in proportion to `n`],
  [`flex_1`], [grow from zero, so that siblings get equal sizes],
)
#columns-of(
  (47%, 1fr),
  heads: ([Laying one thing over others], []),
  [`absolute`], [over what came before it in its div, taking no room; see Section~#num(<sec:layers>)],
  [`inset(n)`, `inset_px`], [how far all of its edges are from the div's],
  [`top(n)`, `right(n)`, `bottom(n)`, `left(n)`], [one edge; also `top_px`, `right_px`, `bottom_px`, `left_px`],
)
#columns-of(
  (47%, 1fr),
  heads: ([Color and shape], []),
  [`bg.ROLE`, `bg_color(color)`], [a background, by role or from a variable; also `bg.transparent`],
  [`bg_opacity(percent)`], [how solid the background is],
  [`text.ROLE`, `text_color(color)`], [the color of text, also of all in a div],
  [`hover.bg.ROLE`, `hover.text.ROLE`], [colors while the mouse is on it],
  [`rounded.`], [corners: `none`, `xs`, `sm`, `md`, `lg`, `xl`, `_2xl`, `_3xl`, `_4xl`, `full`, or `px(n)`],
  [`rounded_l.`, `rounded_r.`, `rounded_t.`, `rounded_b.`], [only the corners on the left, right, top or bottom],
)
#columns-of(
  (47%, 1fr),
  heads: ([Text], []),
  [`text.xs`, `sm`, `base`, `lg`, `xl`], [12, 14 (the default), 16, 18 and 20 pixels],
  [`text._2xl` to `text._9xl`], [`_2xl` 24, `_3xl` 30, `_4xl` 36, `_5xl` 48, `_6xl` 60, `_7xl` 72, `_8xl` 96 and `_9xl` 128],
  [`text.px(n)`], [any size from 1 to 255],
  [`text.left`, `text.center`, `text.right`], [where the text is in its box],
  [`text.fit`], [on one line, in smaller text if it has to be],
  [`font.bold`], [bold],
  [`truncate`], [on one line, with an ellipsis if it doesn't fit],
  [`whitespace_nowrap`], [on one line, at its full width; in a `sw_textarea`, long lines don't wrap],
)
#columns-of(
  (47%, 1fr),
  heads: ([Buttons and other controls], []),
  [`primary`, `secondary`, `accent`, `info`, `success`, `warning`, `error`], [the color],
  [`outline`, `ghost`], [only a line around it, or only text until the mouse is on it],
  [`sm`, `lg`], [smaller or larger: 24 or 40 pixels tall for a button, instead of 32],
  [`icon(icon)`], [an icon before a button's text],
  [`disabled(on)`], [muted, and ignores the mouse],
  [`autofocus`], [on a text field: has the focus when the window opens],
  [`debounce(ms)`], [on a `sw_input`: return `true` once, when the user has stopped typing for so long],
  [`field_sizing_content`], [on a `sw_textarea`: as tall as its text],
  [`tab_size(n)`], [on a `sw_textarea`: the Tab key indents, and a tab is `n` letters wide],
)
#columns-of(
  (47%, 1fr),
  heads: ([Everything else], []),
  [`title(text)`], [what it is for, shown while the mouse is on it],
  [`invisible(on)`], [hidden, but keeps its place],
  [`scroll_into_view(on)`], [scroll the div around it to show it, when `on` turns `true`],
  [`pointer(&p)`, `press(&p)`], [what the mouse is doing to it; see `sw_pointer` in Section~#num(<sec:input>)],
  [`id(text)`], [tells a control of your own from others; see `SW_HERE` in Section~#num(<sec:own>)],
  [`dotted`, `filled`], [for graphs and waveforms: a grid of dots; for waveforms: each peak mirrored],
  [`object_cover`, `object_contain`], [for pictures: fill the box and cut off the rest, which is the default, or show all of it],
)
// end of styles

`ROLE` is a color of the theme: `primary`, `secondary`, `accent`, `neutral`, `info`, `success`, `warning` and `error`, `base_100`, `base_200` and
`base_300`, each of these with a `_content` for text on it (one `base_content` for the three), and `muted`.

== Text and controls

#fns(
  [`sw_label(ui, text, styles...)`], [text, which wraps if it doesn't fit],
  [`sw_btn(ui, text, styles...)`], [a button; true when clicked],
  [`sw_checkbox(ui, text, on, styles...)`], [a box to tick; true when changed],
  [`sw_radio(ui, text, value, choice, styles...)`], [one of several choices; true when changed],
  [`sw_range(ui, value, styles...)`], [a slider from 0 to 100; true when changed],
  [`sw_progress(ui, percent, styles...)`], [a bar filled to a percentage],
  [`SW_ROW_HEIGHT`], [how tall a button is by default: 32],
)

== Text fields

All but the first two are about the most recent field.

#fns(
  [`sw_input(ui, text, capacity, styles...)`], [a field for one line; true when changed],
  [`sw_textarea(ui, text, capacity, styles...)`], [a field for many lines; true when changed],
  [`sw_input_submitted(ui)`], [was Enter pressed in it, or Ctrl+Enter in a textarea?],
  [`sw_input_focus(ui)`], [give it the focus],
  [`sw_input_selection(ui)`], [what is selected, as a `sw_selection`],
  [`sw_selection`], [`start`, `end` and `caret`, in bytes, and `focused`],
  [`sw_input_select(ui, start, end)`], [select from one byte to another],
  [`sw_input_insert(ui, text)`], [type into it, in place of what is selected],
  [`sw_input_backspace(ui)`], [delete what is selected, or one letter],
  [`sw_highlight(ui, from, to, color)`], [color a part of a textarea's text],
)

== Keyboard, mouse and clipboard <sec:input>

#fns(
  [`sw_shortcut(ui, keys)`], [was this pressed, such as `"ctrl+s"`?],
  [`sw_key_held(ui, key)`], [is this key down now?],
  [`sw_pointer`], [what the mouse does, for `sw_s.pointer(&p)`: `over`, `down`, `clicked`, `double_clicked`, `dragged`, the same for the right and middle buttons, `x`, `y`, `dx`, `dy`, `wheel_x`, `wheel_y`, `w`, `h`, and `shift`, `ctrl`, `alt`],
  [`sw_copy(ui, text)`], [put text on the clipboard, after a click or a key],
)

== Components

#fns(
  [`sw_toggle(ui, text, on, styles...)`], [a switch; true when changed],
  [`sw_tabs(ui, names, count, current, styles...)`], [a row of names to pick from; true when changed],
  [`sw_collapse(ui, text, open, styles...)`], [a line that shows or hides what follows; true while open],
  [`sw_stepper(ui, value, min, max, step, styles...)`], [a number between - and + buttons; true when changed],
  [`sw_pad(ui, x, y, styles...)`], [a dot to drag in two directions, from 0 to 1; true when changed],
  [`sw_badge(ui, text, styles...)`], [a small pill of text],
  [`sw_alert(ui, text, styles...)`], [a message across the div],
  [`sw_divider(ui, text, styles...)`], [a line across the div, with text in it or `""`],
  [`sw_stat(ui, title, value, more, styles...)`], [a large number, with a title and a note],
  [`sw_radial_progress(ui, percent, styles...)`], [a ring filled to a percentage],
  [`sw_graph(ui, values, count, styles...)`], [bars for values from 0 to 100],
  [`sw_waveform(ui, samples, count, styles...)`], [a waveform of audio samples from -1 to 1],
)

== Icons and pictures

#fns(
  [`sw_icon(ui, icon, styles...)`], [a Lucide icon from `swan-icons.h`, such as `sw_icon_wifi`],
  [`sw_img(ui, image, styles...)`], [a PNG, JPEG or SVG, by its path or from a `SW_IMAGE`],
  [`SW_IMAGE(name, file)`], [put a picture in the executable],
  [`SW_IMAGE_FOLDER`], [the folder that `SW_IMAGE` looks in, for a build to define],
  [`sw_image`], [what `SW_IMAGE` makes],
)

== Drawing

Those that end in `_argb` take a number, `0xAARRGGBB`, instead of a theme's color.

#fns(
  [`sw_space(ui, w, h, styles...)`], [take a place in the layout to draw in, and return its size],
  [`sw_space_end(ui)`], [stop drawing in it, at the end of a control of your own],
  [`sw_fill(ui, r, radius, color)`], [fill a rectangle],
  [`sw_fill_argb(ui, r, radius, argb)`], [the same, with a number],
  [`sw_border_argb(ui, r, radius, line, fill)`], [fill one with a thin line around it],
  [`sw_line(ui, x1, y1, x2, y2, width, color)`], [a line],
  [`sw_line_argb(ui, x1, y1, x2, y2, width, argb)`], [the same, with a number],
  [`sw_arc(ui, r, width, from, to, color)`], [a part of a ring, in turns from the top],
  [`sw_arc_argb(ui, r, width, from, to, argb)`], [the same, with a number],
  [`sw_path(ui, r, path, grid, width, color)`], [lines along a path, as SVG writes them],
  [`sw_path_argb(ui, r, path, grid, width, argb)`], [the same, with a number],
  [`sw_text(ui, x, y, text, color)`], [a line of text at a point],
  [`sw_text_argb(ui, x, y, text, argb)`], [the same, with a number],
  [`sw_text_in(ui, r, text, styles...)`], [a line of text in the middle of a rectangle],
  [`sw_text_in_argb(ui, r, text, argb, styles...)`], [the same, with a number],
  [`sw_text_width(ui, text)`, `sw_text_height(ui)`], [the size of a line of text],
  [`sw_text_size(ui, text, styles...)`], [its size in those styles],
  [`sw_clip(ui, r, radius) { }`], [draw only inside a rectangle; `radius` is optional],
  [`sw_argb(ui, color)`], [a theme's color as a number],
  [`sw_mix(a, b, amount)`], [one color with some of another],
)

== Controls of your own <sec:own>

#fns(
  [`sw_look_of(ui, style)`], [what the caller's styles ask for, as a `sw_look`],
  [`sw_look`], [the colors, corners, text size and variants to draw with],
  [`SW_HERE`], [this line of code, for `sw_s.id`, to tell two controls apart],
  [`sw_custom(ui, drawing, styles...)`], [draw in physical pixels, with a function that paints],
  [`sw_drawing`], [for `sw_custom`: `width`, `height`, `paint`, `data`, `bytes`],
  [`sw_canvas`], [what `paint` gets: `width`, `height`, `color`, `content`, `track`],
  [`sw_canvas_fill(canvas, r, argb)`], [in `paint`: fill a rectangle],
  [`sw_canvas_blit(canvas, pixels)`], [in `paint`: draw all of the pixels],
)

== Shaders

#fns(
  [`SW_SHADER(name, ...)`], [a shader in the C file],
  [`SW_SHADER_FILE(name, path)`], [a shader in a file of its own],
  [`sw_shader(ui, name, data, styles...)`], [draw it; `data` is optional],
  [`sw_shader_at(ui, name, seconds, data, styles...)`], [draw it as it is at that time],
  [`SW_SHADER_PARTICLES(name, count, ...)`], [particles that live on the GPU],
  [`sw_shader_particles(ui, name, steps, data, styles...)`], [draw them after so many steps],
)

== Colors and themes

#fns(
  [`sw_color`], [a color of the theme, such as `sw_c.primary`, or `SW_PRIMARY` where C needs a constant],
  [`sw_theme`], [a theme: `name`, `colors` and `radius`],
  [`sw_set_theme(ui, name)`], [change to a built-in theme; false if there is none by that name],
  [`sw_set_custom_theme(ui, theme)`], [change to your own],
  [`sw_next_theme(ui)`, `sw_prev_theme(ui)`], [change to the next or previous built-in one, and return its name],
  [`sw_theme_name(ui)`], [the name of the current one],
  [`sw_theme_at(index)`], [the names of the built-in ones, then `NULL`],
  [`sw_theme_find(name)`], [a built-in theme, or `NULL`],
  [`sw_theme_load(theme, path)`], [read one from an Omarchy `colors.toml`],
  [`sw_theme_save(theme, path)`], [write one],
)

== Events

The first eight return an id for `sw_io_cancel`, or 0 if they failed. Callbacks return true to draw again.

#fns(
  [`sw_io_defer(io, fn)`], [call `fn` once, on a later turn of the loop],
  [`sw_io_after(io, ms, fn)`], [call it once, after so many milliseconds],
  [`sw_io_every(io, ms, fn)`], [call it now, and then every so many milliseconds],
  [`sw_io_read(io, fd, buf, len, fn)`], [read once from a file, pipe or socket],
  [`sw_io_stream(io, fd, buf, len, fn)`], [read until the end, a piece at a time],
  [`sw_io_write(io, fd, buf, len, fn)`], [write all of it, then call `fn` once],
  [`sw_io_watch(io, path, fn)`], [call `fn` when a file or folder changes],
  [`sw_io_watch_devices(io, subsystem, fn)`], [call it when a device is added, removed or changed],
  [`sw_io_cancel(io, id)`], [stop one of these],
  [`sw_now_ms()`], [the time in milliseconds, for how long something takes],
  [`sw_io_state(io)`], [the state that its callbacks get],
  [`sw_io_cleanup(io, fn)`], [call `fn` at the end, to free what is in the state],
)

== Tasks

#fns(
  [`sw_task(ui, type, options...)`], [the task of this place in the window; an option is `.max_fps = 5`],
  [`sw_task`], [what that returns: `status`, `error` and `state`],
  [`sw_task_status`], [`SW_TASK_IDLE`, `SW_TASK_RUNNING`, `SW_TASK_DONE`, `SW_TASK_ERROR` or `SW_TASK_CANCELLED`],
  [`sw_task_options`], [the options: `max_fps`],
  [`sw_task_run(task, fn, init)`], [start the work with `fn`, in a copy of `init`],
  [`sw_task_run_thread(task, fn, init)`], [do all of the work in `fn`, on a thread],
  [`sw_task_cancel(task)`], [stop, and keep what it found],
  [`sw_task_reset(task)`], [stop, and go back to an empty state],
  [`sw_task_done(io)`], [in the work: it is finished],
  [`sw_task_fail(io, message)`], [in the work: it failed],
  [`sw_task_on_notify(io, notify)`], [in the work: who gets the events that it sends],
  [`sw_task_notify(io, event)`], [in the work: send one],
  [`sw_notify_fn`], [a function that gets them],
)

== Threads

#fns(
  [`sw_thread`], [what a function on a thread gets],
  [`sw_thread_show(thread)`], [show the state as it is now in the window],
  [`sw_thread_cancelled(thread)`], [should it stop?],
  [`sw_thread_fail(thread, message)`], [the work failed; return after this],
  [`sw_io_thread(io, run, data, done)`], [one level lower: call `run` on a thread, then `done` in the window],
  [`sw_thread_notify(thread, event)`], [send a copy of an event to the task],
)

== Channels

#fns(
  [`sw_channel`], [a queue from one thread to another],
  [`sw_channel_new(type, capacity)`], [make one, for messages of a type],
  [`sw_channel_send(ch, message)`], [put a copy in; false if it is full],
  [`sw_channel_receive(ch, out)`], [take the oldest out; false if it is empty],
  [`sw_channel_free(ch)`], [free it, when both sides have stopped],
  [`sw_io_drain(io, ch, ms, fn)`], [call `fn` for each message, looking every so many milliseconds; for audio],
  [`sw_io_listen(io, ch, fn)`], [call it as soon as something is sent],
  [`sw_channel_fn`], [a function for these two],
)

== Settings

Call these in `start`. The value is kept from one run to the next.

#fns(
  [`sw_io_keep_bool(io, name, value)`], [a `bool`],
  [`sw_io_keep_int(io, name, value, min, max)`], [an `int`],
  [`sw_io_keep_text(io, name, text, capacity)`], [text],
  [`sw_io_keep_choice(io, name, choices, count, current)`], [one of several choices, saved by its name],
)

== Docks and the desktop

#fns(
  [`sw_dock(io, place)`], [make the window a bar at an edge, or put it in a corner],
  [`sw_dock_place`], [`SW_DOCK_TOP`, `_BOTTOM`, `_LEFT`, `_RIGHT`, `_TOP_LEFT`, `_TOP_RIGHT`, `_BOTTOM_LEFT` or `_BOTTOM_RIGHT`],
  [`sw_workspaces(ui, list)`], [the workspaces, and how many; -1 if the compositor doesn't say],
  [`sw_workspace`], [one of them: `id`, `name`, `active`, `urgent`],
  [`sw_go_to_workspace(ui, id)`], [show one],
  [`sw_active_title(ui)`], [the title of the window with the focus],
)

== Reading Linux

These are in `swan-system.h`. Set each struct to zeros before the first read, and keep it for the next.

#fns(
  [`sw_sys_read_cpu(cpu)`], [how busy the CPU is],
  [`sw_sys_read_cores(cores, capacity)`], [the same for each core; returns how many there are],
  [`sw_sys_cpu`], [`percent`, `ready`, `busy`, `total`],
  [`sw_sys_read_memory(memory)`], [memory and swap],
  [`sw_sys_memory`], [`percent`, `total_kib`, `available_kib`, `used_kib`, `swap_total_kib`, `swap_used_kib`],
  [`sw_sys_read_disk(disk, path)`], [how full a disk is],
  [`sw_sys_disk`], [`percent`, `total_bytes`, `used_bytes`, `available_bytes`],
  [`sw_sys_read_disk_io(io, device)`], [how fast it reads and writes],
  [`sw_sys_disk_io`], [`read_bytes_per_second`, `write_bytes_per_second`, `ready`],
  [`sw_sys_read_network(network, interface_name)`], [how fast the network is receiving and sending],
  [`sw_sys_network`], [`rx_bytes_per_second`, `tx_bytes_per_second`, `ready`],
  [`sw_sys_io_sample`], [what the two rates remember between reads],
  [`sw_sys_default_interface(name, size)`], [the name of the interface that leads to the internet],
  [`sw_sys_read_wifi(wifi, interface_name)`], [the Wi-Fi network],
  [`sw_sys_wifi`], [`ssid`, `dbm`],
  [`sw_sys_read_battery(battery)`], [the battery; false without one],
  [`sw_sys_battery_info`], [`percent`, `charging`, `full`, `discharging`, `plugged`, `watts`, `minutes`],
  [`sw_sys_read_temperature(celsius, path)`], [a sensor's temperature],
  [`sw_sys_find_cpu_temperature(path, size)`], [the path of the CPU's sensor],
  [`sw_sys_read_brightness(percent)`], [the brightness of a laptop's screen],
  [`sw_sys_set_brightness(percent)`], [change it],
  [`sw_sys_open_volume()`], [follow the volume: a descriptor for `sw_io_read`],
  [`sw_sys_read_volume(volume)`], [the volume as last heard],
  [`sw_sys_volume`], [`percent`, `muted`, `headphones`],
  [`sw_sys_set_volume(percent)`, `sw_sys_set_muted(muted)`], [change it],
  [`sw_sys_read_host(host)`], [the computer's name and kernel],
  [`sw_sys_host`], [`hostname`, `kernel`],
  [`sw_sys_read_uptime(uptime)`], [how long it has been on, and its load],
  [`sw_sys_uptime`], [`seconds`, `load`, `cores`],
  [`sw_sys_read_processes(table)`], [every process],
  [`sw_sys_processes`], [`items` and `count`],
  [`sw_sys_process`], [`pid`, `name`, `cpu`, `rss_kib`, and `pss_kib` if `has_pss`],
  [`sw_sys_read_pss(process)`], [the memory of one more precisely; slow],
  [`sw_sys_free_processes(table)`], [free them],
)

== For tools and other languages

An app in C doesn't need these. Each call with `styles...` is a macro for a function that takes the styles as an array and a count.
Its name ends in `_with`, or in `_at` if it also takes a text for the place in the code: `sw_label_with`, `sw_btn_at`.

#fns(
  [`sw_surface_with(ui, drawing, backend, styles, count)`], [how shaders reach the screen],
  [`sw_surface`, `sw_surface_backend`], [the Wayland surface that it draws on, and the functions that do it],
  [`sw_run_shot(app)`], [what `sw_run` is under `swan agent`],
  [`sw_shot_btn_at(site, ui, text, styles, count)`], [`sw_btn` under `swan agent`, which notes what it is; so do these:],
  [`sw_shot_range_at(site, ui, value, styles, count)`], [`sw_range`],
  [`sw_shot_checkbox_at(site, ui, text, on, styles, count)`], [`sw_checkbox`],
  [`sw_shot_radio_at(site, ui, text, value, choice, styles, count)`], [`sw_radio`],
  [`sw_shot_toggle_at(site, ui, text, on, styles, count)`], [`sw_toggle`],
  [`sw_shot_tabs_at(site, ui, names, count, current, styles, style_count)`], [`sw_tabs`],
  [`sw_shot_collapse_at(site, ui, text, open, styles, count)`], [`sw_collapse`],
  [`sw_shot_stepper_at(site, ui, value, min, max, step, styles, count)`], [`sw_stepper`],
  [`sw_shot_pad_at(site, ui, x, y, styles, count)`], [`sw_pad`],
  [`sw_shot_shortcut(ui, keys)`], [`sw_shortcut`],
  [`sw_io_open(parent, state, call, data)`], [for `swan run --watch`: events with their own state],
  [`sw_io_bind(ui, io)`], [draw with those],
  [`sw_io_close(io)`], [end them],
  [`sw_backdrop(ui, draw, state)`], [draw the window behind an overlay],
  [`sw_release_surfaces(ui)`], [drop what is on the GPU],
)
