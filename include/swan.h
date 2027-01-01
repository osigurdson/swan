/** @file
 * swan: small Wayland panels and apps in plain C.
 *
 * An app is a state struct and two functions:
 *
 * - start says what the app reacts to: timers, files that change, and data
 *   to read. Each has a callback that updates the state and returns true if
 *   anything shown changed.
 * - draw shows the state with widget calls. It runs after input, and after
 *   a callback reports a change. It should only read the state, not the
 *   system.
 *
 * Widgets return true when the user acted on them, so draw can change the
 * state directly. What only one part of the UI needs, such as whether a menu is
 * open, can stay out of the struct: see sw_state.
 *
 * Layout works like Tailwind's flexbox and grid utilities, and colours like
 * DaisyUI's theme colours:
 *
 *     sw_div(ui, sw_s.flex_row, sw_s.p(2), sw_s.bg.base_200) {
 *       sw_label(ui, "Hello", sw_s.font.bold);
 *       sw_spacer(ui);
 *       if (sw_btn(ui, "OK", sw_s.primary)) ...
 *     }
 *
 * Every widget and container takes optional styles after its required
 * arguments. Styles are members of sw_s, and theme colours are members of
 * sw_c; anything else is a compile error. When a style is given twice, the
 * last one wins.
 *
 * A name that looks like Tailwind's means what Tailwind's does. Two things
 * differ: a div is always a flexbox or a grid, so "flex" is never written,
 * and it has an 8 px gap between children unless a style says otherwise.
 *
 * w, h, min_w, max_h and so on, p, px, py, gap and inset use Tailwind 4 units
 * (4 logical pixels each), so sw_s.px(1.5) pads both sides by 6 px. Append _px
 * for logical pixels, as in sw_s.w_px(70). Window and drawing coordinates stay
 * in logical pixels. Text uses the built-in font (JetBrains Mono Nerd Font). */
#ifndef SWAN_SWAN_H
#define SWAN_SWAN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @defgroup app The app and its window
 * @{ */

/** What draw gets, for everything that is drawn. */
typedef struct sw_ui sw_ui;
/** What start and callbacks get, to set up events. */
typedef struct sw_io sw_io;

/** A rectangle in logical pixels. */
typedef struct sw_rect {
    int x, y, w, h;
} sw_rect;

/** The height of a default button, so custom components can line up. */
#define SW_ROW_HEIGHT 32

/** @} */

/** @defgroup themes Theme colours and themes
 * @{ */

/** The theme colours. Use these, not raw colours, and the app follows the
 * theme. Each background colour has a matching _content colour for text on it;
 * swan uses it automatically for anything inside sw_s.bg.
 *
 * Code writes them as sw_c.primary, sw_c.base_200 and so on. These constants
 * are the same values, for where C needs a constant: static initializers,
 * case labels and the colours of a custom theme. */
typedef enum sw_color {
    SW_PRIMARY,
    SW_PRIMARY_CONTENT,
    SW_SECONDARY,
    SW_SECONDARY_CONTENT,
    SW_ACCENT,
    SW_ACCENT_CONTENT,
    SW_NEUTRAL,
    SW_NEUTRAL_CONTENT,
    SW_BASE_100, /**< the window */
    SW_BASE_200, /**< raised: cards, panels */
    SW_BASE_300, /**< raised further, wells, borders */
    SW_BASE_CONTENT,
    SW_INFO,
    SW_INFO_CONTENT,
    SW_SUCCESS,
    SW_SUCCESS_CONTENT,
    SW_WARNING,
    SW_WARNING_CONTENT,
    SW_ERROR,
    SW_ERROR_CONTENT,
    SW_MUTED, /**< theme colour for secondary text, akin to text-base-content/60
               */
    SW_COLOR_COUNT
} sw_color;

/** @cond */
#define SW__UNUSED __attribute__((unused))
#define SW__JOIN2(a, b) a##b
#define SW__JOIN(a, b) SW__JOIN2(a, b)
/* A build can put a folder before the names in SW_IMAGE, ending with a /. */
#ifndef SW_IMAGE_FOLDER
#define SW_IMAGE_FOLDER ""
#endif
/* swan run --watch compiles apps with -Dsw_run=sw_hot_run. */
#define SW__WATCHED_sw_hot_run 1
/* The names of the theme colours, for sw_c and for the style groups. */
#define SW__ROLES                                                              \
    primary, primary_content, secondary, secondary_content, accent,            \
        accent_content, neutral, neutral_content, base_100, base_200,          \
        base_300, base_content, info, info_content, success, success_content,  \
        warning, warning_content, error, error_content, muted

/** @endcond */

/** The theme colours by name, such as sw_c.primary. They are primary,
 * secondary, accent, neutral, info, success, warning and error, each with a
 * _content colour for what is on it; base_100, base_200, base_300 and
 * base_content for the window and what is in it; and muted for secondary text.
 */
static const struct {
    sw_color SW__ROLES;
} sw_c SW__UNUSED = {
    SW_PRIMARY,  SW_PRIMARY_CONTENT, SW_SECONDARY, SW_SECONDARY_CONTENT,
    SW_ACCENT,   SW_ACCENT_CONTENT,  SW_NEUTRAL,   SW_NEUTRAL_CONTENT,
    SW_BASE_100, SW_BASE_200,        SW_BASE_300,  SW_BASE_CONTENT,
    SW_INFO,     SW_INFO_CONTENT,    SW_SUCCESS,   SW_SUCCESS_CONTENT,
    SW_WARNING,  SW_WARNING_CONTENT, SW_ERROR,     SW_ERROR_CONTENT,
    SW_MUTED,
};

/** A theme: a colour for each sw_color (0xAARRGGBB) and the corner
 * radius of buttons. Built in: "dark" (the default), "light", "nord",
 * "dracula", "catppuccin", "latte", "gruvbox", "solarized", "tokyo-night",
 * "rose-pine", "everforest", "synthwave", "github-dark", "github-light",
 * "one-dark", "night-owl", "ayu", "kanagawa", "nightfox", "oxocarbon",
 * "matte-black", "vantablack", "vague", "vesper", "miasma", "osaka-jade",
 * "flexoki", "flexoki-light", "gruvbox-light" and "rose-pine-dawn";
 * sw_theme_at lists them. In a theme of your own, a colour with some alpha
 * lets what is behind it show through. Under the inside of an outline or a
 * border is the colour of its line, so give those a solid one. */
typedef struct sw_theme {
    const char *name;
    uint32_t colors[SW_COLOR_COUNT];
    int radius;
} sw_theme;

/** @} */

/** @cond */
typedef struct sw_style sw_style;
struct sw_style {
    unsigned short kind, count;
    float value;
    union {
        uint32_t version;
        int ms;
        const sw_style *list;
        struct sw_pointer *pointer;
        const char *id;
    };
};

/** @endcond */

/** @addtogroup app
 * @{ */

/** What swan runs: the app's state and functions, and its window. */
typedef struct sw_app {
    /** Window title and app id; defaults to the executable name. */
    const char *name;
    /** Logical pixels. Each zero dimension fits the initial content after
     * start. Set a size for content that grows later. Tiling compositors
     * may choose another size. */
    int width, height;

    /** Optional: the most that the window is, without swan's title bar. 0 means
     * no limit. Tiled in more space than that, or maximized, the app is in the
     * middle at this size. Around it you see what is behind the window, clicks
     * go there too, and swan neither draws nor stores those pixels. draw and
     * sw_window_rect never see a larger window. It isn't for a dock, which has
     * width and height for this. */
    int max_width, max_height;

    void *state; /**< passed to start, draw and callbacks; may be NULL */
    void (*draw)(sw_ui *ui, void *state); /**< NULL shows the name in a box */

    /** Optional. Called once, before the first draw, to set up timers and
     * other events, as in sw_io_every. io is valid until sw_run returns,
     * so keep it in the state to add or cancel events from draw. */
    void (*start)(sw_io *io, void *state);

    /** Optional, for motion that the app works out, such as springs. Move
     * everything by one small step of the same size each time, and return
     * true while anything still moves. swan calls it steps_per_second times
     * a second (0 means 60) however often it draws, then draws. After false
     * it stops, until input or an event makes swan draw again. It also stops
     * while the window is hidden. */
    bool (*step)(void *state);
    int steps_per_second;

    /** Optional. The most frames a second to draw, never more than the
     * display shows. 0 means 30, plenty for panels. For smooth motion set
     * 60. swan still draws only when something changes. */
    int max_fps;

    /** Optional: a built-in theme by name, or your own theme. Without
     * either, the app follows the desktop's theme as it changes: the one
     * chosen with swan-themes, or else Omarchy's, or else "dark". The
     * SWAN_THEME environment variable overrides all of these, so users can
     * pick a theme without rebuilding. */
    const char *theme;
    const sw_theme *custom_theme;

    /** Optional: styles for the window itself, which is a div that stacks,
     * with 8 px padding and an 8 px gap. For a bar without a margin:
     *
     *     .style = sw_s.p(0),
     *
     * It takes padding, gap, flex_row, justify, items, bg and text, and
     * several in an SW_STYLE. sw_s.p(0) is a function call, so C doesn't
     * allow it in a static or global sw_app: make yours in main.
     *
     * sw_s.bg.transparent shows only what is in the window, such as a round
     * pill, with nothing around it. The mouse goes to what is behind the
     * window, except on
     *   - what has a background, and what sw_fill and sw_border draw
     *   - buttons and other controls, text fields and shaders
     *   - divs that scroll, and widgets with sw_s.pointer, press, hover or
     *     title
     * up to their round corners, from sw_s.rounded. So padding and gaps let
     * it through, and so do text, lines and drawings without one of those.
     * For a gap that keeps the mouse, as from a button to the menu it opens,
     * put an empty sw_div with sw_s.pointer there. Edges are to the nearest
     * logical pixel, as in all of Wayland. */
    sw_style style;
} sw_app;

/** Open the window and run until it is closed. Returns 0 on a clean exit, or
 * nonzero on error. Needs io_uring (Linux 5.11 or later, and not blocked by
 * the system or a container).
 *
 * SWAN_SHOT=out.png renders the initial content without Wayland or io_uring
 * and exits. It runs each timer SWAN_SHOT_TICKS times first, and doesn't wait
 * for sw_io_read, sw_io_write or sw_io_watch. A sw_task gets as many turns of
 * its own. SWAN_SHOT_SCALE and SWAN_SHOT_TICKS default to 1. SWAN_SHOT_TIME
 * shows it after that many seconds, with their steps done. SWAN_SHOT_SIZE is
 * another size for the window, such as 760x440, up to the app's max_width and
 * max_height. SWAN_SHOT_INPUT is what the user does first, a line for each:
 * "type 2+2", "key ctrl+s", "click OK", "hover 40,120", or what else swan agent
 * has: "wait 3" for time to pass, "tasks hold" and "tasks run". Keys have the
 * names that sw_shortcut has for them. A click or the mouse goes to a place in
 * the window, or to the first text that says just that. It prints a warning
 * about what is outside the div or window around it, and about text that is cut
 * off. The input and the warnings are only in debug builds and those of swan
 * agent. SWAN_SHOT_RESULT names a file for what swan agent reads. A window that
 * isn't solid gives a picture with an alpha channel. */
int sw_run(const sw_app *app);
/** @cond */
/* What sw_run is in those builds, by -Dsw_run=sw_run_shot. Apps don't call it,
 * so that others leave out the code. */
int sw_run_shot(const sw_app *app);
/** @endcond */

/** Where a dock goes: a bar at an edge of the screen, or something small in a
 * corner. */
typedef enum sw_dock_place {
    SW_DOCK_TOP = 1,
    SW_DOCK_BOTTOM,
    SW_DOCK_LEFT,
    SW_DOCK_RIGHT,
    SW_DOCK_TOP_LEFT,
    SW_DOCK_TOP_RIGHT,
    SW_DOCK_BOTTOM_LEFT,
    SW_DOCK_BOTTOM_RIGHT,
} sw_dock_place;

/** Make the app's window a dock. Call it from start:
 *
 *     static void start(sw_io *io, void *data) { sw_dock(io, SW_DOCK_TOP); }
 *
 * An edge is a bar: other windows keep clear of it. If the app has no size, it
 * is as long as the edge, and as thick as its content; sw_app's width or height
 * makes it shorter, in the middle. A corner is over other windows, and is the
 * size of its content if the app has none. As in any window, content that grows
 * later needs a size from the start. With sw_s.bg.transparent for the window
 * that is no loss: what is empty isn't seen, and lets the mouse through.
 *
 * A dock has no title bar. Clicking it leaves the keyboard where it was, unless
 * it has a text field, so sw_shortcut does nothing in one without. When its
 * monitor is unplugged it moves to another. The compositor chooses the monitor,
 * unless the SWAN_MONITOR environment variable names one, such as DP-3: then it
 * waits for that one. Later calls, from a callback, move it.
 *
 * Hyprland, Sway, niri and KDE have docks. GNOME doesn't: there it is an
 * ordinary window. */
void sw_dock(sw_io *io, sw_dock_place place);

/** Seconds since the app's first frame: the same clock as f.time in a shader.
 * It stays the same throughout a frame. To show how long ago something
 * happened, keep the time it did. */
float sw_time(sw_ui *ui);

/** @} */

/** @defgroup events Timers, files, pipes and devices
 *
 * Callbacks run on the thread that called sw_run, never during draw, so
 * they can change the state freely but shouldn't block. Return true to draw
 * again. Each call returns an id for sw_io_cancel, or 0 on failure.
 * @{ */

/** The state passed to callbacks in this scope (the app's state for the io
 * passed to start). */
void *sw_io_state(sw_io *io);

/** Call fn(state) once when this scope ends, after its events have stopped
 * using state. Cleanups run in reverse registration order. Use them only to
 * release resources, never to post notifications or start new work. */
void sw_io_cleanup(sw_io *io, void (*fn)(void *state));

/** Call fn once on a later turn of the loop. Defer the next batch of a job
 * to let input, timers and drawing run between batches. If it takes more than
 * 100 ms in all, sw_io_thread is better. */
int sw_io_defer(sw_io *io, bool (*fn)(sw_io *io, void *state));

/** Call fn once after at least ms milliseconds. Zero defers. Negative fails. */
int sw_io_after(sw_io *io, int ms, bool (*fn)(sw_io *io, void *state));

/** Call fn before the next draw, then every ms milliseconds. */
int sw_io_every(sw_io *io, int ms, bool (*fn)(sw_io *io, void *state));

/** Read up to len bytes from a file, pipe or socket without blocking, then
 * call fn once. n is the number of bytes, or 0 at the end. Call sw_io_read
 * again from fn for more. Keep fd open and buf in place until fn runs or
 * sw_io_cancel returns. In a sw_task, an error fails the task, with the
 * system's message, and fn isn't called. Elsewhere fn gets a negative errno. */
int sw_io_read(sw_io *io, int fd, void *buf, size_t len,
               bool (*fn)(sw_io *io, void *state, ptrdiff_t n));

/** Read a file, pipe or socket to its end: calls fn for each piece, and with 0
 * at the end. Otherwise as sw_io_read. It reads the next piece into buf after
 * fn has returned. An error is the end too. */
int sw_io_stream(sw_io *io, int fd, void *buf, size_t len,
                 bool (*fn)(sw_io *io, void *state, ptrdiff_t n));

/** Write all len bytes to a file, pipe or socket without blocking, then call fn
 * once, with n the same as len. If the other end is slow, that takes as long as
 * it does. Keep fd open and buf as it is until then. Errors are as for
 * sw_io_read. A part may have been written by then, and also after sw_io_cancel
 * or when the window closes.
 *
 * Start the next write to the same fd from fn, so that they stay in order. An
 * app that uses this isn't ended by SIGPIPE when the other end has gone, unless
 * it has set that signal itself. */
int sw_io_write(sw_io *io, int fd, const void *buf, size_t len,
                bool (*fn)(sw_io *io, void *state, ptrdiff_t n));

/** Call fn each time the file at path is written, created, replaced or
 * deleted, or when an entry of the folder at path is. It isn't called for the
 * file as it is now. The kernel doesn't report changes in /proc and /sys: use
 * sw_io_watch_devices or sw_io_every for those. */
int sw_io_watch(sw_io *io, const char *path,
                bool (*fn)(sw_io *io, void *state));

/** Call fn each time the kernel reports a device added, removed or changed.
 * subsystem picks a kind, named as in /sys/class or /sys/bus: "power_supply"
 * for chargers and batteries, "usb", "block", "net", "drm" for monitors, or
 * NULL for all. One action often reports several times, and fn also runs again
 * over the next 3 seconds because drivers can update their readings late. So
 * read what you show again and return true only if it differs. Some hardware
 * doesn't report every change, such as battery percent: add a slow sw_io_every
 * for those. */
int sw_io_watch_devices(sw_io *io, const char *subsystem,
                        bool (*fn)(sw_io *io, void *state));

/** The time now, in milliseconds, for how long something takes or when it ends.
 * It starts anywhere, only goes forward, and can be used in any thread. Better
 * than counting the calls of sw_io_every, as one can come late or not at all.
 * swan agent check --wait moves it, which it can't with the system's clocks.
 *
 *     s->ends = sw_now_ms() + 25 * 60 * 1000; // in Start
 *     s->left = s->ends - sw_now_ms();        // every 100 ms, in tick */
int64_t sw_now_ms(void);

/** Stop an event by id. Its callback isn't called again. Does nothing
 * if it already finished. */
void sw_io_cancel(sw_io *io, int id);

/** @} */

/** @defgroup threads Work on other threads, and channels between them
 *
 * Most work is better off in a sw_task, which has sw_task_run_thread.
 * @{ */

/** What a function on a thread of its own gets, for the calls that tell the
 * window something. */
typedef struct sw_thread sw_thread;
/** Call run(thread, data) on a thread of its own, then done(io, state, data)
 * here, like any callback. For a function that needs the CPU for longer than a
 * frame or two, or a library call that can't be divided. What waits for a file
 * or a pipe is better off with sw_io_read.
 *
 * run works on data itself, not on a copy: leave it alone until done is called.
 * In a sw_task, data is its state or a part of it. run puts the result there
 * too, and draw can show it once done has been called. It may not use a sw_ui,
 * a sw_io or anything else that others can change meanwhile. Several calls with
 * a part each use several cores. Each has a thread, so don't make many more
 * calls at once than there are cores.
 *
 * When a task ends, its run continues but done isn't called, and the struct and
 * its cleanups wait for it. sw_io_cancel, closing the window and a reload of
 * swan run --watch wait until run returns. So if it takes long, it should look
 * at sw_thread_cancelled now and then, and return early. swan agent shot has no
 * threads and calls run between frames. */
int sw_io_thread(sw_io *io, void (*run)(sw_thread *thread, void *data),
                 void *data, bool (*done)(sw_io *io, void *state, void *data));
/** Is the result no longer wanted? Work that takes long looks now and then, and
 * returns early if so. */
bool sw_thread_cancelled(const sw_thread *thread);

/** From run, in a sw_task: tell the task something on the way, such as how far
 * the work is.
 *
 *     sw_thread_notify(thread, &(struct update){ .percent = 40 });
 *
 * As sw_task_notify, but the struct is copied, and notify(state, event) gets
 * the copy a moment later in the window's thread. They arrive in order, all of
 * them before done, and none after the task has ended. Never waits for the
 * window. All are kept until it has time, so send one at every percent, not at
 * every step. The copy is shallow: don't send pointers to what run changes. */
#define sw_thread_notify(thread, ...)                                          \
    sw_thread_notify_bytes((thread), (__VA_ARGS__), sizeof *(__VA_ARGS__))
void sw_thread_notify_bytes(sw_thread *thread, const void *event, size_t size);

/** A queue of messages from one thread to one other. Use a separate channel for
 * the other direction. */
typedef struct sw_channel sw_channel;
/** A new channel, for up to capacity messages of a type. All slots are
 * allocated up front. Returns NULL for invalid sizes, allocation failure or
 * platforms without lock-free size_t atomics. */
#define sw_channel_new(type, capacity)                                         \
    sw_channel_new_bytes(sizeof(type), (capacity))
sw_channel *sw_channel_new_bytes(size_t size, size_t capacity);

/** Send a copy of one message. Returns false if the channel is full, and never
 * waits. The copy is shallow: keep anything reached through a pointer alive
 * until the receiver is finished with it. */
bool sw_channel_send(sw_channel *ch, const void *message);
/** Copy out the oldest message. Returns false without touching out if there is
 * none, and never waits. In the window's thread, sw_io_drain and sw_io_listen
 * do this for you. */
bool sw_channel_receive(sw_channel *ch, void *out);
/** Free a channel. Stop both users and detach any listener first. */
void sw_channel_free(sw_channel *ch);

/** What sw_io_drain and sw_io_listen call with each message, in order. It can
 * use the message until it returns. Return true to draw again. Don't free the
 * channel from it. */
typedef bool (*sw_channel_fn)(sw_io *io, void *state, const void *message);
/** Receive from a channel by looking every ms milliseconds, at least 1. For
 * audio: sending to such a channel never allocates, locks or makes a system
 * call. A long queue is emptied over several turns, so that the window stays
 * responsive. Returns an id for sw_io_cancel, or 0 on failure, also if the
 * channel has a receiver already. Cancelling leaves the channel and its
 * producer alone. */
int sw_io_drain(sw_io *io, sw_channel *ch, int ms, sw_channel_fn fn);
/** Receive from a channel as soon as something is sent. For producers other
 * than audio, as sending can then make a system call to wake the window.
 * Otherwise as sw_io_drain. Call it before the producer starts. The channel
 * stays like this until it is freed. */
int sw_io_listen(sw_io *io, sw_channel *ch, sw_channel_fn fn);

/** @} */

/** @defgroup settings Settings (preferences) that are saved between runs
 *
 * Call these in start to keep a value from one run to the next. The state holds
 * the default. A saved value replaces it at once, and swan saves it whenever
 * the app changes it, so there is nothing more to do:
 *
 *     sw_io_keep_int(io, "volume", &s->volume, 0, 100);
 *
 * Names are of letters, digits, _ and -. They are what is saved, so fields can
 * move, and settings can be added and removed. Give a setting a new name if
 * its meaning changes. One that was never changed isn't saved, and follows the
 * default of a later version. A saved value that doesn't fit is ignored.
 *
 * The value must stay where it is until sw_run returns. This is for a handful
 * of settings: not for documents, nor for secrets.
 *
 * They are in ~/.config/NAME/NAME.toml, after the executable, or for an app
 * still in its project folder, in .build/NAME.prefs.toml there.
 * SWAN_PREFS_FILE names another file, or if empty, none. SWAN_SHOT only reads
 * a file named that way, and never writes.
 * @{ */

/** Keep a bool. */
void sw_io_keep_bool(sw_io *io, const char *name, bool *value);
/** Keep a whole number, from min to max. */
void sw_io_keep_int(sw_io *io, const char *name, int *value, int min, int max);
/** Keep text, which sw_input can edit. capacity is the size of its array. */
void sw_io_keep_text(sw_io *io, const char *name, char *text, size_t capacity);
/** Keep one of several choices, such as sw_tabs shows. It is saved as its text,
 * so choices can be added and reordered. If their labels may be translated or
 * reworded, pass other names here that stay the same. */
void sw_io_keep_choice(sw_io *io, const char *name, const char *const *choices,
                       int count, int *current);

/** @} */

/** @defgroup window The window's size, and layouts that depend on it
 * @{ */

/** Current window bounds in logical pixels, including root padding.
 * During initial measurement, dimensions that fit the content are zero.
 * draw runs again with the actual size before painting. */
sw_rect sw_window_rect(sw_ui *ui);

/** Is the window at least 480 px wide? Swan's own, for small panels; see sw_sm.
 */
bool sw_xs(sw_ui *ui);
/** Is the window at least 640 px wide? To choose a layout by the window's
 * width, as Tailwind's prefixes do. sw_sm and the others are true from their
 * size up, so sm:flex-row is
 *
 *     sw_div(ui, sw_sm(ui) ? sw_s.flex_row : sw_s.flex_col)
 *
 * and sw_sm(ui) is still true in a large window. A window that fits its
 * content counts as narrow while it is first measured. Tailwind has no names
 * for heights: compare sw_window_rect(ui).h with the height that your layout
 * needs. */
bool sw_sm(sw_ui *ui);
/** Is the window at least 768 px wide? See sw_sm. */
bool sw_md(sw_ui *ui);
/** Is the window at least 1024 px wide? See sw_sm. */
bool sw_lg(sw_ui *ui);

/** The room inside the div around this call, without its padding, as { 0, 0, w,
 * h }. So a component can suit the place it is in instead of the window, as
 * with Tailwind's container queries, whose sm is from 384 px and lg from 512:
 *
 *     sw_div(ui, sw_s.w_full) {
 *       bool wide = sw_div_rect(ui).w >= 384;
 *       sw_div(ui, wide ? sw_s.flex_row : sw_s.flex_col) { ... }
 *     }
 *
 * It is from the last frame: 0 at first, and swan draws again when it changes.
 * Give the div a size that doesn't depend on what you choose, such as w_full or
 * flex_1 with min_w(0), or the two could go back and forth. */
sw_rect sw_div_rect(sw_ui *ui);

/** Is the window too small for the normal layout? True under 256 px wide or
 * 180 px tall, as tiles can be. A side sized to fit its content never counts.
 * Check it first in draw, show a smaller version and return. */
bool sw_tiny(sw_ui *ui);

/** @} */

/** @defgroup desktop Workspaces and the active window, for bars
 *
 * Swan draws again when any of this changes. Hyprland, Sway and niri are known
 * to have both. Elsewhere, and in SWAN_SHOT, there may be neither.
 * @{ */

/** One of the desktop's workspaces. */
typedef struct sw_workspace {
    uint64_t id; /**< for sw_key and sw_go_to_workspace; not used again */
    const char *name;
    bool active; /**< shown now; with several monitors, one is on each */
    bool urgent; /**< a window there wants attention */
} sw_workspace;

/** The workspaces of all monitors, in order. Returns how many, or -1 if the
 * compositor doesn't say. The list is valid until draw returns.
 *
 *     const sw_workspace *w;
 *     int count = sw_workspaces(ui, &w);
 *     for (int i = 0; i < count; i++)
 *       sw_key(ui, w[i].id)
 *         if (sw_btn(ui, w[i].name, w[i].active ? sw_s.primary : sw_s.ghost))
 *           sw_go_to_workspace(ui, w[i].id); */
int sw_workspaces(sw_ui *ui, const sw_workspace **list);
/** Ask the compositor to show a workspace. Does nothing if it has gone. */
void sw_go_to_workspace(sw_ui *ui, uint64_t id);
/** The title of the window with the focus, which can be this one. "" if there
 * is none, or the compositor doesn't say. Valid until draw returns. */
const char *sw_active_title(sw_ui *ui);

/** @} */

/** @defgroup styles Size, place, colour and text, as members of sw_s
 * @{ */

/** What the mouse is doing to the widget with sw_s.pointer(&p). The call that
 * draws the widget fills p in, and swan draws again when any of it changes.
 *
 *     sw_pointer p;
 *     sw_rect r = sw_space(ui, 200, 24, sw_s.pointer(&p));
 *     if (p.down) s->volume = p.x * 100 / r.w; (keep it in range)
 *
 * It works on a div, a label, a button or a drawing: sw_space and sw_custom.
 * To colour a div under the mouse, use sw_s.hover. For anything else that
 * depends on p.over, keep p in your state, as the div's own styles are chosen
 * before p is filled in. */
typedef struct sw_pointer {
    bool over; /**< the mouse is on it, or on something in it */
    /** A button is held, having gone down on it, wherever the mouse is now;
     * and once more as it is let go. */
    bool down, right_down, middle_down;
    /** Pressed and let go on it; true once per click. Clicks on a button in a
     * div are the button's, not the div's. A right or middle click goes to
     * the nearest one that has sw_s.pointer. */
    bool clicked, right_clicked, middle_clicked;
    bool double_clicked;   /**< the second of two quick clicks, also clicked */
    bool dragged;          /**< the mouse moved while a button was down */
    bool shift, ctrl, alt; /**< held, or were at the click */
    /** Notches of the wheel turned over it; right and down are positive. In a
     * div that scrolls, wheel_y stays 0 and the div scrolls. */
    float wheel_x, wheel_y;
    /** Where, from its top left; past its edges in a drag. Follows every
     * movement over a drawing, and elsewhere only in a drag. */
    float x, y;
    float dx, dy; /**< how far the drag moved since the last frame */
    float w, h;   /**< its size on screen; 0 on the first frame */
} sw_pointer;

/** Several styles under one name, to use wherever a style can go:
 *
 *     const sw_style card = SW_STYLE(sw_s.p(4), sw_s.bg.base_200);
 *     sw_div(ui, card, sw_s.gap(1)) { ... }
 *
 * Like any local array, the list is gone at the end of the block it is
 * written in, so don't return one from a function or keep it in the state.
 *
 * It can also hold none. So a control of your own can take styles just as
 * sw_btn does, with a macro of the same name after the function:
 *
 *     static void pad(sw_ui *ui, int *x, sw_style style) { ... }
 *     #define pad(...) pad_args(__VA_ARGS__, )
 *     #define pad_args(ui, x, ...) pad(ui, x, SW_STYLE(__VA_ARGS__))
 *
 *     pad(ui, &x);
 *     pad(ui, &x, sw_s.w_full, sw_s.rounded.xl);
 *
 * In pad, pass style on to sw_space or sw_div, after your defaults, because
 * the last value wins. */
#define SW_STYLE(...)                                                          \
    ((sw_style){ .kind = SW__BUNDLE,                                           \
                 .count = sizeof((const sw_style[]){                           \
                              { .kind = SW__BUNDLE_START }, __VA_ARGS__ }) /   \
                              sizeof(sw_style) -                               \
                          1,                                                   \
                 .list = (const sw_style[]){ { .kind = SW__BUNDLE_START },     \
                                             __VA_ARGS__ } })

/** @cond */
struct sw__bg_styles {
    sw_style SW__ROLES;
    sw_style transparent; /* no background, whatever came before */
};
struct sw__rounded_styles {
    sw_style none, xs, sm, md, lg, xl, _2xl, _3xl, _4xl, full;
    sw_style (*px)(float n);
};

/** @endcond */

/** Every style, as sw_s.NAME. */
struct sw__styles {
    /** How a div lays out its children: in a row, stacked as it does without
     * these, or in a grid. grid_cols(n) puts them in n equal columns, filled
     * row by row. The last of the three given wins, so a
     * window's width can choose:
     *
     *     sw_div(ui, wide ? sw_s.flex_row : sw_s.flex_col)
     *
     * A grid that is taller than its rows need shares the rest between them,
     * so with grow(1) a grid of buttons fills the window. */
    sw_style flex_row, flex_col;
    sw_style (*grid_cols)(int n);
    /** On a child of a grid: how many columns or rows it covers. In a narrow
     * grid, no more columns than there are. */
    sw_style (*col_span)(int n), (*row_span)(int n);
    /** With flex_row: what doesn't fit goes on to another line. */
    sw_style flex_wrap;

    /** Width and height. Without these, things take their natural size. */
    sw_style (*w)(float n), (*h)(float n);
    sw_style (*w_px)(float n), (*h_px)(float n);
    /** All of the width or the height that the parent has. */
    sw_style w_full, h_full;
    /** For a sw_space whose w and h are what it holds, as a button's are:
     * it stretches as a div does, and isn't squeezed below them. */
    sw_style w_auto, h_auto;
    /** Limits on the width, whatever else sets it. The room that a growing
     * child can't use goes to its siblings. If the two conflict, min_w wins.
     * As in CSS, min_w also replaces what the contents need, so that with
     * min_w(0) flex_1 siblings are equal however much is in them. */
    sw_style (*min_w)(float n), (*max_w)(float n);
    sw_style (*min_w_px)(float n), (*max_w_px)(float n);
    /** Limits on the height, whatever else sets it. With overflow_y_auto, max_h
     * makes a list as tall as what is in it, up to where it scrolls. */
    sw_style (*min_h)(float n), (*max_h)(float n);
    sw_style (*min_h_px)(float n), (*max_h_px)(float n);

    /** Space inside (padding): all round, left and right, top and bottom. */
    sw_style (*p)(float n), (*px)(float n), (*py)(float n);
    sw_style (*p_px)(float n), (*px_px)(float n), (*py_px)(float n);
    /** Space between a div's children, 8 px by default; gap(0) for none. */
    sw_style (*gap)(float n), (*gap_px)(float n);

    /** grow shares a div's spare room in proportion to n. flex_1 starts
     * from zero and grows by 1, so flex_1 siblings get equal sizes, unless
     * one needs more for its contents. A child that scrolls never does. A div
     * only has spare room when it is bigger than its contents: give it a
     * size, w_full or grow in its own parent. */
    sw_style (*grow)(float n);
    sw_style flex_1;

    /** How a div aligns its children: justify along its direction (left to
     * right with flex_row), items across it. As in Tailwind, items
     * stretch across by default: with flex_row, children are as tall as
     * the row, with text at the top; stacked, as wide. Bars, graphs and
     * custom spaces keep their own size. Use items.center to line up a
     * row of mixed heights, such as a label next to a button, and
     * items.baseline for text of different sizes, so that it all stands on
     * one line. */
    struct {
        sw_style start, center, end, between;
    } justify;
    struct {
        sw_style start, center, end, stretch, baseline;
    } items;

    /** Lay a widget over what came before it in its div, which is laid out as
     * if it weren't there. inset, top, right, bottom and left are how far
     * its edges are from the div's, whose padding doesn't count. inset
     * sets all four. Opposite edges stretch a div, so inset(0) covers it:
     *
     *     sw_div(ui, sw_s.flex_1) {
     *       sw_shader(ui, lake, sw_s.flex_1);
     *       sw_div(ui, sw_s.absolute, sw_s.inset(0), sw_s.p(3)) { ... }
     *     }
     *
     * A minus moves an edge outside. There is no "relative" to write: it is
     * always the div around it. Later widgets are on top, so put these last.
     * A background, control or drawing keeps the mouse from what it covers,
     * unless that is a div around it. Plain divs and labels let it through. */
    sw_style absolute;
    sw_style (*inset)(float n), (*inset_px)(float n);
    sw_style (*top)(float n), (*right)(float n);
    sw_style (*bottom)(float n), (*left)(float n);
    sw_style (*top_px)(float n), (*right_px)(float n);
    sw_style (*bottom_px)(float n), (*left_px)(float n);

    /** Scroll a div that stacks its children, such as a long list, or a grid,
     * when they don't fit. Give it a height, flex_1 or grow in a bounded
     * parent. Wheel and touchpad input follow the pointer. Drag the thumb or
     * click its track to page. The offset follows the div's identity. Change
     * its sw_key to start at the top. */
    sw_style overflow_y_auto;
    /** Keep a list's current item in sight: scroll the div around this
     * widget, no further than needed, when the condition turns true, like
     * scrollIntoView({ block: "nearest" }) in a browser. Then the user can
     * scroll away. Put it on every item, true for one of them:
     *
     *     sw_btn(ui, name[i], sw_s.scroll_into_view(i == current)); */
    sw_style (*scroll_into_view)(bool condition);
    /** Ask what the mouse is doing to this widget; see sw_pointer. */
    sw_style (*pointer)(sw_pointer *p);
    /** Ask what the mouse is doing to a control that is only pressed or
     * dragged, such as a button. As pointer, but it isn't drawn again as the
     * mouse moves over it, so x and y are where the last change was. Only the
     * left button counts; the others and the wheel go to what is around it. */
    sw_style (*press)(sw_pointer *p);
    /** Tells a control from others like it, when the line that draws it is
     * the same for all of them; see SW_HERE. Put it before the caller's
     * styles. A div with one is a control too, and takes sw_s.primary and
     * so on without complaint, for you to read with sw_look_of. */
    sw_style (*id)(const char *id);

    /** Background and text colour. Text inside a background uses that
     * background's _content colour unless sw_s.text says otherwise;
     * sw_s.text on a div applies to everything inside it. For a colour in
     * a variable, use bg_color(sw_c.primary) and text_color.
     * sw_s.bg.transparent is no background. */
    struct sw__bg_styles bg;
    sw_style (*bg_color)(sw_color color), (*text_color)(sw_color color);
    /** How solid the background of a div, label or sw_space is, from 0 to
     * 100 percent: bg-base-100/50 is sw_s.bg.base_100, sw_s.bg_opacity(50).
     * What is inside stays solid. */
    sw_style (*bg_opacity)(float percent);

    /** Text: its size, its side and its colour, as in sw_s.text.lg,
     * sw_s.text.right and sw_s.text.muted. */
    struct {
        /** 12, 14 (the default), 16, 18, 20, 24, 30, 36, 48, 60, 72, 96
         * and 128 px. A C name can't start with a digit, hence _2xl. */
        sw_style xs, sm, base, lg, xl, _2xl, _3xl, _4xl, _5xl, _6xl, _7xl, _8xl,
            _9xl;
        sw_style (*px)(float n); /**< any size, 1 to 255 px */
        /** Keep a label on one line, in smaller text when it doesn't
         * fit, as text-fit does in CSS: for the number on a calculator
         * or a clock. Its height stays the same. From 12 px on, it
         * ends with an ellipsis instead. */
        sw_style fit;
        /** Where text sits in its box: labels default to the left,
         * buttons to the centre. Labels only show a difference when
         * they're wider than their text (w_full, a fixed w, or
         * stretched in a column). */
        sw_style left, center, right;
        sw_style SW__ROLES; /**< text colours: sw_s.text.muted */
    } text;
    /** Bold text. */
    struct {
        sw_style bold;
    } font;
    /** Keep a label on one line, and end it with an ellipsis when it doesn't
     * fit. It gives up width when its row is too narrow, even without
     * flex_1. Labels only. */
    sw_style truncate;
    /** Keep a label on one line, at its full width. In a sw_textarea, long
     * lines don't wrap, and it scrolls sideways. */
    sw_style whitespace_nowrap;

    /** Colours while the mouse is on a div, label or sw_space, or on
     * something in it, as hover:bg-base-300 in Tailwind:
     *
     *     sw_div(ui, sw_s.bg.base_200, sw_s.hover.bg.base_300) { ... }
     *
     * They win over sw_s.bg and sw_s.text wherever they are in the list.
     * Clicks still go to what is around it; add sw_s.pointer to take them.
     * Buttons and other controls have a hover look of their own. */
    struct {
        struct sw__bg_styles bg;
        struct {
            sw_style SW__ROLES;
        } text;
    } hover;

    /** Round corners: none, xs, sm, md, lg, xl, _2xl, _3xl, _4xl, full or
     * px(n). Tailwind 4's radii, 2 to 32 px; full is a pill. */
    struct sw__rounded_styles rounded;
    /** Round only the two corners on the left, right, top or bottom. The last
     * one given for a corner wins, so rounded.xl, rounded_l.none has them on
     * the right. Controls that draw their own box, such as buttons, take only
     * rounded. */
    struct sw__rounded_styles rounded_l, rounded_r, rounded_t, rounded_b;

    /** Colours for buttons and other controls, like DaisyUI's btn-primary.
     * On a div or a label, use sw_s.bg.primary or sw_s.text.primary. */
    sw_style primary, secondary, accent, info, success, warning, error;
    /** Button and badge variants: a line in the colour, and only text until
     * hovered. A ghost text field has no box at all. On a div, outline draws
     * the edge of its sw_s.bg, and text inside is in that colour. */
    sw_style outline, ghost;
    /** A button with an icon from swan-icons.h before its text. With "" as
     * its text it is square, with only the icon. */
    sw_style (*icon)(const char *icon);
    /** What a widget is for, in a few words, shown while the mouse is on it,
     * as an HTML title is. For a button with only an icon or a short name:
     *
     *     sw_btn(ui, "", sw_s.icon(sw_icon_save), sw_s.title("Save"))
     *
     * It is above the widget, or below if there is no room, and never leaves
     * the window. On a div it is for all in it that has none of its own. */
    sw_style (*title)(const char *title);
    /** A disabled button, range or sw_space keeps its size and ignores the
     * mouse. Buttons and ranges look muted. */
    sw_style (*disabled)(bool condition);
    /** Keep the place of a widget, or of a div and all in it, but don't show
     * it: a line that comes and goes then doesn't move the rest. The mouse
     * and the Tab key pass it by. */
    sw_style (*invisible)(bool condition);

    /** Sizes for buttons, inputs and progress bars; not text, which has
     * sw_s.text.sm. A size sets height, padding and text size together.
     * Heights in px (small/default/large): buttons and inputs 24/32/40,
     * progress 6/8/12, ranges 16/20/24. */
    sw_style sm, lg;

    /** Focus the first marked input on the initial frame. Later frames
     * leave focus to the user, even after Escape clears it. */
    sw_style autofocus;

    /** sw_input edits the buffer immediately, but returns true once after
     * ms without another edit. Enter and clearing the field flush a pending
     * edit. Losing focus keeps it pending, removing the field forgets it.
     * Pass 0 for the usual immediate return. */
    sw_style (*debounce)(int ms);

    /** How a sw_textarea grows and indents. field_sizing_content: as tall as
     * its text, to scroll along with what is beside it in a sw_div.
     * tab_size(n): the Tab key indents, with the tabs or spaces the text has
     * already, and a tab is n letters wide instead of 8. Enter keeps the
     * indent. Escape, then Tab, leaves the field. */
    sw_style field_sizing_content;
    sw_style (*tab_size)(int n);

    /** How a graph or waveform is drawn, and how a picture fits its box. For
     * graphs and waveforms, dotted is a grid of dots. For waveforms, filled
     * mirrors each column's peak about zero. Combine them for a dotted
     * peak envelope.
     *
     * On a sw_img of another shape than its box: object_cover, the default,
     * fills the box and cuts off what sticks out. object_contain shows all of
     * the picture, with the div or sw_s.bg beside it.
     *
     * Each pair is one style by two names, as every app has this list in it. */
    union {
        sw_style dotted, object_contain;
    };
    union {
        sw_style filled, object_cover;
    };

    /** Reuse a div's pixels until its version changes. Keep drawing inside
     * its bounds. A panel over a shader that moves needs this, or it is
     * painted again for every frame. Nested versions invalidate independently.
     * draw, layout and button handling still run every frame. */
    sw_style (*cache)(uint32_t version);
};

/** @} */

/** @defgroup layout Divs and spacers
 * @{ */

/** A div: a box that holds other widgets. It stacks them unless a style such as
 * sw_s.flex_row or sw_s.grid_cols says otherwise, and divs nest. The window
 * itself is a div that stacks, with 8 px padding; see style in sw_app.
 *
 *     sw_div(ui, sw_s.flex_row, sw_s.gap(1)) {
 *       sw_label(ui, "Hello");
 *     }
 *
 * sw_div opens the container, runs the block once, then closes it: a for loop
 * that runs once, like list_for_each in Wayland and kernel code. return, break
 * or goto inside the block skip the close, so to leave early, close it first:
 *
 *     sw_div(ui) {
 *       if (!data) {
 *         sw_div_end(ui);
 *         return;
 *       }
 *       ...
 *     }
 *
 * An empty div, such as a gap or a bar of colour, is written with { } and not
 * with a semicolon.
 *
 * swan stops at the end of draw if a div is left open. */
#define sw_div(...)                                                            \
    for (int SW__ONCE =                                                        \
             (SW__CALL2(sw_div_begin_at, SW__SITE, __VA_ARGS__, ), 0);         \
         SW__ONCE < 1; SW__ONCE = 1, sw_div_end(SW__FIRST(__VA_ARGS__, )))

/** Close the open div: only to leave a block early, as sw_div says. */
void sw_div_end(sw_ui *ui);

/** Empty space that takes the spare room in a div: put one between things to
 * push them apart. */
void sw_spacer(sw_ui *ui);

/** @} */

/** @defgroup state Items of a list, and state of a part of the UI
 * @{ */

/** Give a repeated item a stable uint64_t key, unique within its parent.
 * This groups its widgets without affecting layout. Like a div, close it
 * with sw_key_end(ui) before leaving early via return, break or goto. */
#define sw_key(ui, key)                                                        \
    for (int SW__ONCE = (sw_key_begin((ui), (key)), 0); SW__ONCE < 1;          \
         SW__ONCE = 1, sw_key_end(ui))
void sw_key_begin(sw_ui *ui, uint64_t key);
/** Close the open sw_key: only to leave a block early. */
void sw_key_end(sw_ui *ui);

/** State for one part of the UI, such as whether a section is open. It is like
 * useState in React, but gives you a pointer, so there is nothing to set:
 *
 *     static void section(sw_ui *ui, const char *title) {
 *         bool *open = sw_state(ui, bool);
 *
 *         if (sw_btn(ui, title))
 *             *open = !*open;
 *         if (*open)
 *             sw_label(ui, "Here is some more.");
 *     }
 *
 * It starts as 0. Call it anywhere in draw, as often as you like, also in an
 * if: it needs no function or sw_div of its own. Each one is known by its type,
 * the line it is on, and the div or sw_key around it. When the same line runs
 * again there, as in a loop or a function called twice, by order too. So if the
 * first of three goes away, the others each get the state of the one before,
 * even with a sw_div for each. Give items that can come, go or move a key:
 *
 *     sw_key(ui, item->id)
 *         section(ui, item->name);
 *
 * swan forgets it after a frame that doesn't ask for it. So don't keep the
 * pointer, or put anything in it that needs freeing. What you would save, or
 * show somewhere else, belongs in the app's own state: sw_app's .state.
 *
 * In a control of your own, right after its sw_space, it belongs to that space
 * and follows its sw_s.id. sw_space_end ends that. */
#define sw_state(ui, type)                                                     \
    ((type *)sw_state_bytes((ui), SW__SITE, #type, sizeof(type)))
void *sw_state_bytes(sw_ui *ui, const char *site, const char *type,
                     size_t size);

/** @} */

/** @defgroup tasks Work that takes longer than a frame
 *
 * On a thread, see also sw_thread_cancelled and sw_thread_notify. swan agent
 * runs a task to its end between frames. To see one that is running, and to
 * cancel it, use its --tasks hold.
 * @{ */

/** What a task is doing. */
typedef enum {
    SW_TASK_IDLE,
    SW_TASK_RUNNING,
    SW_TASK_DONE,
    SW_TASK_ERROR,
    SW_TASK_CANCELLED,
} sw_task_status;

/** A task, as sw_task returns it. draw only reads it. */
typedef struct {
    sw_task_status status;
    const char *error; /**< owned by Swan until reset or the next run */
    /** Of the last run, or zeroed before the first. A new run has a new one.
     * The old one can still be read until the end of the frame. */
    const void *state;
} sw_task;

/** What gets the events of a run; see sw_task_on_notify. */
typedef void (*sw_notify_fn)(void *state, const void *event);

/** Optional settings of a sw_task, after its type:
 *
 *     sw_task(ui, struct load, .max_fps = 5)
 *
 * max_fps limits how often the work can cause a frame, for numbers that would
 * change too fast to read. The last change is always drawn, and so is the end
 * of the work, at once. 0 is no limit but the app's own. */
typedef struct {
    int max_fps;
    int unused; /**< lets sw_task fill in none */
} sw_task_options;

/** Work for a component that takes longer than a frame, such as reading
 * a file:
 *
 *     sw_task *task = sw_task(ui, struct load);
 *     const struct load *l = task->state;
 *     if (sw_btn(ui, "Load"))
 *         sw_task_run(task, load, &(struct load){ .path = p->path });
 *     if (task->status == SW_TASK_DONE)
 *         show(ui, l->text);
 *
 * sw_task finds its task like sw_state, and lives as long: call it in every
 * frame. Everything about the work is in one struct of the given type. The work
 * fills it in, and draw shows it. draw only reads the task and its state.
 *
 * A task does one thing at a time, so running it again cancels what it was
 * doing. Cancelling leaves what it has found. Resetting goes back to idle, with
 * an empty state.
 *
 * To do something once when it is done, such as adding the result to a list,
 * keep in the app's state that a result is wanted: set it where you run the
 * task, and clear it when draw sees SW_TASK_DONE. */
#define sw_task(ui, ...) SW__TASK((ui), __VA_ARGS__, )
#define SW__TASK(ui, type, ...)                                                \
    sw_task_at(ui, SW__SITE, "sw_task " #type, sizeof(type),                   \
               &(sw_task_options){ .unused = 0, __VA_ARGS__ })
sw_task *sw_task_at(sw_ui *ui, const char *site, const char *type, size_t size,
                    const sw_task_options *options);
/** Stop a task. What it has found stays in its state. */
void sw_task_cancel(sw_task *task);
/** Stop a task and go back to idle, with an empty state. */
void sw_task_reset(sw_task *task);

/** Run a task, with a new state: a copy of *init, or zeros if init is NULL.
 * init has to be a struct of the task's type. Calls fn(io, state) at once to
 * start the work: with sw_io_stream, sw_io_after or the others, on this io.
 * Their callbacks get the same state. It lasts until the kernel is done with
 * the run, even if the component goes away, so keep the buffers of reads in it.
 *
 * The run goes on until sw_task_done or sw_task_fail. If fn or a callback
 * returns with nothing left to wait for, the task fails, so a request that
 * can't be started needs no check of its own when there is only one. */
void sw_task_run(sw_task *task, bool (*fn)(sw_io *io, void *state),
                 const void *init);

/** Run a task that keeps the CPU busy: calls fn(thread, state) on a thread of
 * its own. The rest is as for sw_task_run. When it returns, the task is done.
 *
 * The state that fn gets is the thread's own copy. sw_thread_show copies it to
 * task->state for draw, and so does returning. For what draw should see on the
 * way, call it now and then, such as at every percent. Each call copies the
 * state, and only the newest copy is kept for the window.
 *
 * Look at sw_thread_cancelled now and then and return if it is true, as closing
 * the window waits for fn. After sw_thread_fail, return: the task fails with a
 * copy of the message. */
void sw_task_run_thread(sw_task *task,
                        void (*fn)(sw_thread *thread, void *state),
                        const void *init);
/** From the thread of sw_task_run_thread: let draw see a copy of the state as
 * it is now. */
void sw_thread_show(sw_thread *thread);
/** From the thread of sw_task_run_thread: the task fails with a copy of this
 * message. Then return. */
void sw_thread_fail(sw_thread *thread, const char *message);

/** Say what gets the events of a run: notify(state, event) gets what
 * sw_thread_notify and sw_task_notify send. Call it first in fn. */
void sw_task_on_notify(sw_io *io, sw_notify_fn notify);

/** Send an event of a run: calls notify straight away, with an event that can
 * be on the stack. Only fn and callbacks of io can call it. notify may cancel
 * the task, or run it again: then the rest of this run's calls do nothing.
 * Draws again, whatever the callback returns. */
void sw_task_notify(sw_io *io, const void *event);
/** End a run that went well, and whatever it was still waiting for. Draws
 * again, whatever the callback returns. */
void sw_task_done(sw_io *io);
/** End a run with an error, and whatever it was still waiting for. The message
 * is copied. Draws again, whatever the callback returns. */
void sw_task_fail(sw_io *io, const char *message);

/** @} */

/** @defgroup controls Labels, buttons and other controls
 *
 * Those that change something return true when they did, and take
 * sw_s.disabled. One that your app never calls adds nothing to its size. Each
 * is made of the public calls, so your own can do the same: see the drawing
 * topic.
 * @{ */

/** Text to read, in UTF-8. When it doesn't fit it goes on to the next line, at
 * a space or a hyphen; sw_s.truncate and sw_s.whitespace_nowrap keep it on one.
 * "\n" starts a new line. */
#define sw_label(...) SW__CALL2(sw_label_with, __VA_ARGS__, )

/** A button labelled with text. Returns true on the frame after it was clicked.
 * Identity follows the source file and line within the enclosing scopes.
 * Repeated calls at one site use occurrence order. Wrap each item in
 * sw_key(ui, item.id) if that order can change, including in helpers.
 *
 * The keyboard doesn't reach buttons: give it a key with sw_shortcut. A click
 * takes the focus from a text field, unless you call sw_input_focus after it.
 */
#define sw_btn(...) SW__CALL3(sw_btn_at, SW__SITE, __VA_ARGS__, )

/** A slider for a whole number from 0 to 100: drag it, or click anywhere on it.
 * Returns true when it changed *value. sw_s.bg for the fill, and
 * sw_s.disabled works too. 120 px wide unless sized.
 *
 *     if (sw_range(ui, &s->volume, sw_s.w_full)) set_volume(s->volume); */
#define sw_range(...) SW__CALL3(sw_range_at, SW__SITE, __VA_ARGS__, )

/** A box to tick (checkbox), with text after it: click either. Returns true
 * when it changed *on. sw_s.primary and so on for its colour, sw_s.sm, sw_s.lg,
 * sw_s.disabled. It never shortens its text: for one that may be too long, use
 * "" and a sw_label with sw_s.truncate beside it, with
 * sw_s.pointer to tick it by a click there too, and sw_s.title to name the box.
 *
 *     if (sw_checkbox(ui, "Start at login", &s->start)) save(s); */
#define sw_checkbox(...) SW__CALL4(sw_checkbox_at, SW__SITE, __VA_ARGS__, )

/** One of several choices. It is picked while *value is choice, and a click
 * makes it so. Returns true when it changed *value. Styles as for
 * sw_checkbox.
 *
 *     sw_radio(ui, "Small", &s->size, SMALL);
 *     sw_radio(ui, "Large", &s->size, LARGE); */
#define sw_radio(...) SW__CALL5(sw_radio_at, SW__SITE, __VA_ARGS__, )

/** A checkbox that looks like a switch. */
#define sw_toggle(...) SW__CALL4(sw_toggle_at, SW__SITE, __VA_ARGS__, )

/** A row of count names, of which *current is picked, from 0:
 *
 *     static const char *const names[] = { "Day", "Week" };
 *     sw_tabs(ui, names, 2, &s->tab);
 *     if (s->tab == 0) ... */
#define sw_tabs(...) SW__CALL5(sw_tabs_at, SW__SITE, __VA_ARGS__, )

/** A line of text to click, to show or hide what follows. Unlike the others it
 * returns whether it is open:
 *
 *     if (sw_collapse(ui, "Advanced", &s->advanced)) {
 *       sw_checkbox(ui, "Verbose", &s->verbose);
 *     } */
#define sw_collapse(...) SW__CALL4(sw_collapse_at, SW__SITE, __VA_ARGS__, )

/** A whole number between - and + buttons, from min to max in steps of step.
 * Returns true when it changed.
 * sw_s.sm, sw_s.lg, sw_s.outline and sw_s.ghost are for the buttons.
 *
 *     sw_stepper(ui, &s->guests, 1, 8, 1); */
#define sw_stepper(...) SW__CALL6(sw_stepper_at, SW__SITE, __VA_ARGS__, )

/** A dot to drag in two directions. *x and *y go from 0 to 1, with 0, 0 at the
 * lower left. 160 x 96 unless sized. */
#define sw_pad(...) SW__CALL4(sw_pad_at, SW__SITE, __VA_ARGS__, )

/** @} */

/** @defgroup input Text fields, the keyboard and the clipboard
 * @{ */

/** A text field of one line. Pass a writable, NUL-terminated string and
 * its capacity in bytes including the terminator. Returns true on edit,
 * or when the edit settles with sw_s.debounce(ms).
 * The buffer is borrowed only for the duration of the call.
 *
 * sw_s.text.right and center are for numbers and codes. sw_s.px is the space
 * beside the text, 12 px by default: with sw_s.ghost, px(0) lines it up with
 * the labels around it. */
#define sw_input(...) SW__INPUT(SW__SITE, __VA_ARGS__, )
/** A text field of many lines. Otherwise as sw_input. Long lines wrap, Enter
 * starts a new one, and it scrolls when the text is taller than the box: 80 px,
 * or any sw_s.h.
 *
 *     sw_textarea(ui, s->note, sizeof s->note, sw_s.w_full, sw_s.h(40)); */
#define sw_textarea(...) SW__TEXTAREA(SW__SITE, __VA_ARGS__, )
/** Did Enter land in the most recent sw_input this frame? Or Ctrl+Enter in the
 * most recent sw_textarea? */
bool sw_input_submitted(sw_ui *ui);

/** What is selected in a text field, in bytes from the start of its text. caret
 * is where typing goes: at start or at end. */
typedef struct sw_selection {
    size_t start, end, caret;
    bool focused;
} sw_selection;
/** What is selected in the most recent text field. */
sw_selection sw_input_selection(sw_ui *ui);
/** Select from start to end in the most recent text field, and scroll there.
 * With both the same, that is where the caret goes. If you have just changed
 * the text yourself, they are places in the new one. */
void sw_input_select(sw_ui *ui, size_t start, size_t end);
/** Give the most recent text field the focus. To never let go of it, as when it
 * is the only one, call this on every frame. */
void sw_input_focus(sw_ui *ui);
/** Type into the most recent text field, for a key on screen, an emoji picker
 * or a completion: in place of what is selected, or at the caret. It gets the
 * focus, takes as much as fits, and can undo it. swan then draws again, and in
 * that frame sw_input returns true, as if the user had typed it:
 *
 *     sw_input(ui, s->text, sizeof s->text);
 *     if (sw_btn(ui, "\u03c0")) sw_input_insert(ui, "\u03c0");
 *
 * After sw_input_select, it replaces that; "" deletes it. */
void sw_input_insert(sw_ui *ui, const char *text);
/** Do what the Backspace key does in the most recent text field: delete what is
 * selected, or one letter. */
void sw_input_backspace(sw_ui *ui);

/** Colour the most recent sw_textarea's text, from one byte up to another, as
 * for keywords in code. Go from the start of the text to its end.
 *
 *     sw_highlight(ui, 0, 4, sw_c.primary); */
void sw_highlight(sw_ui *ui, size_t from, size_t to, sw_color color);

/** Was this key or shortcut pressed? "ctrl+s", "ctrl+shift+f", "alt+1", "f5",
 * "escape". Also enter, space, tab, backspace, delete, insert, home, end,
 * page_up, page_down, up, down, left and right. A text field with the focus
 * keeps the keys it uses, such as letters and ctrl+c. Holding it down counts
 * once: for as long as it is held, use sw_key_held. */
bool sw_shortcut(sw_ui *ui, const char *keys);

/** Put text on the clipboard, in answer to a click or a key, as compositors
 * ignore it otherwise:
 *
 *     if (sw_btn(ui, "Copy"))
 *       s->copied = sw_copy(ui, s->hash);
 *
 * False without a clipboard, as in SWAN_SHOT, or if text is empty or over
 * 1 MiB. Unless a clipboard manager keeps it, it goes when the app closes. */
bool sw_copy(sw_ui *ui, const char *text);
/** Is this key down now? For moving while it is held: one key, by the same
 * names, whatever Shift, Ctrl and Alt do. None are while a text field has the
 * focus. Keep the answer in your state, and move in a timer:
 *
 *     s->move = sw_key_held(ui, "d") - sw_key_held(ui, "a"); */
bool sw_key_held(sw_ui *ui, const char *key);

/** @} */

/** @defgroup display Text, numbers, icons and pictures to look at
 * @{ */

/** A badge: a small pill of text, for a count or a status. sw_s.outline works
 * too. */
#define sw_badge(...) SW__CALL2(sw_badge_with, __VA_ARGS__, )

/** A message across the div, such as "Saved" with sw_s.success. */
#define sw_alert(...) SW__CALL2(sw_alert_with, __VA_ARGS__, )

/** A line across the div, with text in its middle, or "" for only a line. */
#define sw_divider(...) SW__CALL2(sw_divider_with, __VA_ARGS__, )

/** A number that matters: a title, the value in large bold text, and more about
 * it. "" leaves out the last. sw_s.text is for the value's colour. A long value
 * gets smaller to fit.
 *
 *     sw_stat(ui, "Downloads", "31K", "This month"); */
#define sw_stat(...) SW__CALL4(sw_stat_with, __VA_ARGS__, )

/** One of the Lucide icons in swan-icons.h, which an app includes too. 20 x 20;
 * 16 with sw_s.sm, 24 with sw_s.lg, or any sw_s.w and sw_s.h. sw_s.text is for
 * its colour. An app only has the icons it uses in it.
 *
 *     sw_icon(ui, sw_icon_wifi, sw_s.text.success); */
#define sw_icon(...) SW__CALL2(sw_icon_with, __VA_ARGS__, )

/** A picture from a PNG, JPEG or SVG file:
 *
 *     sw_img(ui, "/home/me/cover.jpg", sw_s.w(40), sw_s.h(40),
 *            sw_s.rounded.lg);
 *
 * With only a width or a height it keeps its shape. With neither it is as large
 * as the picture, a logical pixel for each of its own, but no wider than the
 * div around it. In a box of another shape see sw_s.object_cover.
 *
 * swan reads the file on a thread, only while it is in sight, so a large
 * picture doesn't hold up the window. Until it is there, and if it can't be
 * shown, its place is a quiet sw_c.base_300, or sw_s.bg. What is wrong with a
 * file is printed once. The path "" is for no picture, and prints nothing.
 *
 * Each frame looks whether the file has changed. To have that frame when it
 * does, sw_io_watch it. In memory is only what is shown, 4 bytes for each pixel
 * on screen, and for 10 seconds after. Up to 64 million pixels and 128 MB.
 *
 * An SVG is drawn for the size it is shown at, so it is sharp at any. Swan
 * draws its shapes, lines, colours and gradients, but not text, use, clip-path,
 * mask, filter, style sheets or dashes, and prints it once if a file has them.
 * Its currentColor is black. Up to 16 MB. */
#define sw_img(...) SW__IMG(__VA_ARGS__, )
/** A picture inside the executable, as an installed app has no folder of
 * pictures with it. From the same kinds of file as sw_img. At the top of a C
 * file, with a name for sw_img:
 *
 *     SW_IMAGE(logo, "logo.png");
 *     sw_img(ui, logo, sw_s.w(12));
 *
 * The file is looked for where the compiler runs, such as your project's
 * folder, and in its -I folders. swan run --watch reads the file itself, so a
 * large one doesn't slow it down. */
#if SW__JOIN(SW__WATCHED_, sw_run)
#define SW_IMAGE(name, file)                                                   \
    static const sw_image name SW__UNUSED = { .path = SW_IMAGE_FOLDER file }
#else
#define SW_IMAGE(name, file)                                                   \
    __asm__(".section .rodata.sw_image_" #name ",\"a\",%progbits\n"            \
            "sw_image_" #name ":\n"                                            \
            ".incbin \"" SW_IMAGE_FOLDER file "\"\n"                           \
            "sw_image_" #name "_end:\n"                                        \
            ".byte 0\n"                                                        \
            ".previous\n");                                                    \
    extern const unsigned char sw_image_##name[],                              \
        sw_image_##name##_end[] __attribute__((visibility("hidden")));         \
    static const sw_image name SW__UNUSED = {                                  \
        .data = sw_image_##name,                                               \
        .end = sw_image_##name##_end,                                          \
    }
#endif

/** A bar filled to percent (0 to 100), sw_s.bg for the fill. */
#define sw_progress(...) SW__CALL2(sw_progress_with, __VA_ARGS__, )

/** sw_progress as a ring, with the percentage in it. Unless sized, 64 x 64;
 * 40 with sw_s.sm, which leaves out the text, and 96 with sw_s.lg. For
 * another text in it, draw the ring with sw_arc. */
#define sw_radial_progress(...)                                                \
    SW__CALL2(sw_radial_progress_with, __VA_ARGS__, )

/** A bar graph of count values (0 to 100), oldest first, sw_s.bg for the
 * bars. sw_s.dotted draws levels on a grid of dots, using the peak when
 * samples share a column. 160 x 48 unless sized. */
#define sw_graph(...) SW__CALL3(sw_graph_with, __VA_ARGS__, )

/** A waveform of count audio samples (-1 to 1) around a centre line, each
 * column spanning its samples' min to max. sw_s.bg for the wave.
 * 160 x 48 unless sized. Any length works; it's reduced as it's called. */
#define sw_waveform(...) SW__CALL3(sw_waveform_with, __VA_ARGS__, )

/** @} */

/** @defgroup drawing Drawing, for controls of your own
 * @{ */

/** Claim w x h logical pixels at the next spot in the layout, then optional
 * styles: sw_s.bg and sw_s.rounded draw its background, sw_s.pointer asks about
 * the mouse, and sizes such as sw_s.w_full win over w and h. Returns the space
 * as { 0, 0, width, height }: drawing calls that follow are relative to its
 * top-left corner, until the next widget or container.
 * A size that depends on what is around it comes from the last frame. When it
 * changes, swan draws again. */
#define sw_space(...) SW__SPACE(SW__SITE, __VA_ARGS__, )
/** End a control of your own, so that what the caller draws next isn't put on
 * top of it, but in the div around it. The same goes for its sw_state.
 * Optional: the next widget does it too. */
void sw_space_end(sw_ui *ui);

/** Fill r with a theme colour. radius rounds the corners; a radius of half the
 * height or more makes a pill. 0 gives square corners. */
void sw_fill(sw_ui *ui, sw_rect r, int radius, sw_color color);

/** Draw a line of UTF-8 text with its top-left corner at (x, y). */
void sw_text(sw_ui *ui, int x, int y, const char *text, sw_color color);

/** The width of a line of text, for centring it. */
int sw_text_width(sw_ui *ui, const char *text);
/** The height of a line of text. */
int sw_text_height(sw_ui *ui);

/** Inside this block, drawing only shows inside a rectangle: for example, a
 * level fill that stays inside a pill. An optional radius rounds its corners.
 * Clips don't nest. Before leaving the block early, call sw_clip_end(ui).
 *
 *     sw_clip(ui, r, r.h / 2) {
 *       sw_fill(ui, level, 0, sw_c.primary);
 *     } */
#define sw_clip(...)                                                           \
    for (sw_ui *SW__ONCE =                                                     \
             sw__clip_open((struct sw__clip){ .ui = __VA_ARGS__ });            \
         SW__ONCE; sw_clip_end(SW__ONCE), SW__ONCE = NULL)
void sw_clip_begin(sw_ui *ui, sw_rect r, int radius);
/** Close the open clip: only to leave a block early. */
void sw_clip_end(sw_ui *ui);

/** sw_fill with a raw colour, 0xAARRGGBB with straight alpha: for what a theme
 * colour can't do, such as a faint tint. */
void sw_fill_argb(sw_ui *ui, sw_rect r, int radius, uint32_t argb);
/** sw_text with a raw colour. */
void sw_text_argb(sw_ui *ui, int x, int y, const char *text, uint32_t argb);
/** A theme colour as a raw one, 0xAARRGGBB. */
uint32_t sw_argb(sw_ui *ui, sw_color color);

/** Text in the middle of r, top to bottom, cut off at the space's edges.
 * Styles: sw_s.text for its size, colour and side (left, unless center or
 * right), and sw_s.font.bold. Without a colour it suits the background. */
#define sw_text_in(...) SW__TEXT_IN(__VA_ARGS__, )
/** sw_text_in with a raw colour: sw_text_in_argb(ui, r, text, argb, styles...).
 */
#define sw_text_in_argb(...) SW__TEXT_IN_ARGB(__VA_ARGS__, )
/** The width and height of text in those styles, as { 0, 0, w, h }. */
#define sw_text_size(...) SW__CALL2(sw_text_size_with, __VA_ARGS__, )

/** Fill r with a line around it, as thin as the screen allows from 1 px. */
void sw_border_argb(sw_ui *ui, sw_rect r, int radius, uint32_t line,
                    uint32_t fill);
/** A line of any slant, with round ends. */
void sw_line(sw_ui *ui, float x1, float y1, float x2, float y2, float width,
             sw_color color);
/** sw_line with a raw colour. */
void sw_line_argb(sw_ui *ui, float x1, float y1, float x2, float y2,
                  float width, uint32_t argb);
/** Part of the ring that just fits in r, with round ends. from and to are in
 * turns, clockwise from the top: 0 to 0.25 is the top right quarter. */
void sw_arc(sw_ui *ui, sw_rect r, float width, float from, float to,
            sw_color color);
/** sw_arc with a raw colour. */
void sw_arc_argb(sw_ui *ui, sw_rect r, float width, float from, float to,
                 uint32_t argb);
/** Lines along a path in SVG's notation, the d of a path element, with round
 * ends and corners. The path is on a grid of grid x grid, which is made to fit
 * r; width is in pixels. For a tick in a box of 20 x 20:
 *
 *     sw_path(ui, r, "M5 12l5 5L20 7", 24, 2, sw_c.primary); */
void sw_path(sw_ui *ui, sw_rect r, const char *path, float grid, float width,
             sw_color color);
/** sw_path with a raw colour. */
void sw_path_argb(sw_ui *ui, sw_rect r, const char *path, float grid,
                  float width, uint32_t argb);
/** Mix two raw colours: an amount of 0 is a and 1 is b. For shades such as a
 * hover. */
uint32_t sw_mix(uint32_t a, uint32_t b, float amount);

/** What styles ask for, as sw_look_of finds it. Colours are 0xAARRGGBB. */
typedef struct sw_look {
    /** The colours around it: its parent's background and text. */
    uint32_t surface, content;
    bool has_bg, has_text;   /**< were these given? If not, they are 0. */
    uint32_t bg, bg_content; /**< bg_content: for text on bg */
    uint32_t text;
    int radius;       /**< from sw_s.rounded, or -1; not rounded_l and so on */
    int theme_radius; /**< the theme's own, as buttons use */
    int text_px;      /**< or 0 */
    bool sm, lg, outline, ghost, bold, disabled;
    bool left, centre, right; /**< where text sits, if given */
    const char *icon;         /**< or NULL */
} sw_look;
/** What a caller's styles ask for, so that your control can follow them. Then
 * give the style to sw_space for its size and place, with a clear background:
 *
 *     sw_look look = sw_look_of(ui, style);
 *     sw_pointer p;
 *     sw_rect r = sw_space(ui, 120, look.lg ? 20 : 16, sw_s.press(&p), style,
 *                          sw_s.bg.transparent);
 *     sw_fill_argb(ui, r, 4, look.disabled ? look.content : look.bg); */
sw_look sw_look_of(sw_ui *ui, sw_style style);

/** This line of the source, for sw_s.id. swan tells controls apart by the line
 * of their sw_space and their order, so when one above comes or goes, a drag
 * could move to another. Give the line of the caller, and it can't:
 *
 *     #define pad(...) pad_args(__VA_ARGS__, )
 *     #define pad_args(ui, x, ...) \
 *             pad(ui, x, SW_STYLE(sw_s.id(SW_HERE), __VA_ARGS__)) */
#define SW_HERE SW__SITE

/** What the paint function of a sw_drawing draws on, in physical pixels. It is
 * temporary, with the origin at the component's top left. color is sw_s.bg
 * (default primary), content the parent's text colour, and track the theme's
 * sw_c.base_300. */
typedef struct sw_canvas {
    int width, height;
    uint32_t color, content, track;
} sw_canvas;

/** A drawing for sw_custom, which is painted once its final size is known.
 * Width and height are natural logical sizes, or 0 to stretch. */
typedef struct sw_drawing {
    int width, height;
    void (*paint)(const sw_canvas *, const void *data, size_t bytes);
    const void *data;
    size_t bytes;
} sw_drawing;

/** Show a sw_drawing: pass a pointer to it, then optional styles. Swan copies
 * bytes of data immediately (not objects reached through pointers). Paint only
 * with sw_canvas_fill and sw_canvas_blit. sw_s.rounded clips it. A cached frame
 * may call paint zero or several times. */
#define sw_custom(...) SW__CALL2(sw_custom_with, __VA_ARGS__, )

/** Fill a local rectangle in physical pixels, clipped to the canvas. */
void sw_canvas_fill(const sw_canvas *canvas, sw_rect r, uint32_t argb);

/** Paint a full canvas of tightly packed, straight 0xAARRGGBB pixels, top row
 * first. Clipping and alpha blending match sw_canvas_fill. */
void sw_canvas_blit(const sw_canvas *canvas, const uint32_t *pixels);

/** @} */

/** @defgroup shaders Pictures drawn by the GPU
 *
 * Experimental. Shaders are in the Slang language. They need slangc to build
 * and Vulkan to be seen; an app without one needs neither. Where there is no
 * Vulkan, the app says so in the terminal and runs without them: what is behind
 * a shader shows in its place, such as its sw_s.bg.
 *
 * If the app is as good without its shaders, say so in a comment in its C file,
 * and swan build leaves them out where slangc, Python or Vulkan's headers are
 * missing, instead of failing:
 *
 *     swan-shaders: optional
 * @{ */

/** A shader, for sw_shader to show in part of the window.
 *
 *     SW_SHADER(glow,
 *         float4 main(SwanFragment f) {
 *             return float4(f.theme.glow(1.0 - length(f.at)), 1);
 *         }
 *     );
 *     sw_shader(ui, glow, sw_s.grow(1));
 *
 * It takes styles as any drawing does: a size, sw_s.pointer and so on. Without
 * a size it is 300 by 150, as a canvas is in a browser, and stretches like
 * other items. sw_s.flex_1 fills the room that is left, and sw_s.rounded.xl
 * rounds its corners. Names must be unique within the app.
 *
 * f.uv runs from top left to bottom right, and f.size is the size in physical
 * pixels. f.at is the position with (0, 0) in the centre and y from -1 at the
 * top to 1 at the bottom. x runs to plus or minus the width over the height, so
 * circles stay round.
 *
 * f.time is sw_time(ui), the seconds since the app's first frame. A shader that
 * uses it moves by itself, up to max_fps, without events or draw; one that
 * doesn't runs again only when something changes. It stops while it is out of
 * view. To pause it or show another moment, give the time yourself, 0 or more:
 *
 *     sw_shader_at(ui, name, seconds, ...)
 *
 * Colour from the theme, so the shader suits all of them. These are sRGB
 * float3, and the gradients are cached, so cheap to call:
 *
 *     f.theme.base100, f.theme.primaryContent, ...  every theme colour
 *     f.theme.glow(x)      background to bright core as x goes 0 to 1, for
 *                          light, heat and density
 *     f.theme.bands(t)     loops through primary, secondary and accent, with
 *                          shadows and highlights, every time t goes up by 1:
 *                          for contours, waves, noise and fractals. Add a
 *                          clock to t to make it flow
 *     mixOKLab(a, b, t)    blends without going grey, unlike lerp
 *     lighten(c, x)  darken(c, x)  saturateColor(c, x)
 *     toOKLab  fromOKLab  toOKLCH  fromOKLCH
 *
 * To pass values from the app, define a struct in the same C file and take
 * it as a second argument:
 *
 *     struct view { float x, y, zoom; int steps; };
 *     SW_SHADER(map, float4 main(SwanFragment f, view v) { ... });
 *     sw_shader(ui, map, &view, sw_s.grow(1));
 *
 * Fields are float, int or uint32_t, or arrays of them, up to 64 KB; up to 112
 * bytes costs the least. A plain number that the file defines, as in
 * #define COUNT 8, can be an array's size, and works in the shader too. Swan
 * copies the struct, and runs the shader again when it changes. If the picture
 * follows from how long ago something happened, send the sw_time(ui) it did. If
 * the app has to work out each move from the last, do that in the app's step.
 */
#ifndef SW_NO_SHADERS
#define SW_SHADER(name, ...)                                                   \
    void sw_shader_##name##_draw(sw_ui *, float, uint32_t, const void *,       \
                                 size_t, const sw_style *, int)
#else /* swan build left them out: they take up their space, and are empty */
#define SW_SHADER(name, ...)                                                   \
    static void sw_shader_##name##_paint(const sw_canvas *canvas,              \
                                         const void *data, size_t bytes) {     \
        (void)canvas, (void)data, (void)bytes;                                 \
    }                                                                          \
    SW__UNUSED static void sw_shader_##name##_draw(                            \
        sw_ui *ui, float seconds, uint32_t steps, const void *data,            \
        size_t bytes, const sw_style *styles, int count) {                     \
        (void)seconds, (void)steps, (void)data, (void)bytes;                   \
        sw_drawing empty = { 0, 0, sw_shader_##name##_paint, NULL, 0 };        \
        sw_surface_with(ui, &empty, NULL, styles, count);                      \
    }                                                                          \
    _Static_assert(1, "takes the semicolon")
#endif
/** A shader from a file of its own: SW_SHADER_FILE(glow, "glow.slang"); */
#define SW_SHADER_FILE(name, path) SW_SHADER(name, path)
/** Show a shader: sw_shader(ui, name, styles...), or with a pointer to its
 * struct after the name. SW_SHADER has the details. */
#define sw_shader(...) SW__DRAW_SHADER(__VA_ARGS__, SW__NO_STYLE, )
/** Show a shader at a time that you choose, in seconds: sw_shader_at(ui, name,
 * seconds, ...), and the rest as for sw_shader. */
#define sw_shader_at(...) SW__DRAW_SHADER_AT(__VA_ARGS__, SW__NO_STYLE, )

/** A shader of particles that live on the GPU, thousands of them:
 *
 *     struct world { float x, y, pull; };
 *     SW_SHADER_PARTICLES(sparks, 4096,
 *         struct Particle { float2 at, velocity; };
 *         Particle start(SwanStep s) { ... }
 *         void step(inout Particle p, SwanStep s, world w) { ... }
 *         SwanSpot spot(Particle p) { ... }
 *         float4 main(SwanFragment f, world w) { ... }
 *     );
 *     sw_shader_particles(ui, sparks, steps, &world, sw_s.grow(1));
 *
 * start places a particle. step moves it by one fixed tick. spot gives its
 * look as { at, radius, light, tint }, in f.at's units. main colours a pixel
 * from f.light, the sum over the particles there, and f.tint, their average
 * tint from 0 to 1. s has index, count, step and aspect, the largest x.
 * random(a, b) is 0 to 1 and depends only on a and b.
 *
 * steps is how many ticks there have been: count them in the app's step. Swan
 * runs the ones the GPU hasn't done, so drawing again moves nothing. Set it
 * back to 0 to start again. Each SW_SHADER_PARTICLES is one set of particles,
 * wherever it is drawn. */
#define SW_SHADER_PARTICLES(name, count, ...) SW_SHADER(name, __VA_ARGS__)
/** Show particles: sw_shader_particles(ui, name, steps, styles...), or with a
 * pointer to their struct after steps. */
#define sw_shader_particles(...) SW__DRAW_PARTICLES(__VA_ARGS__, )

/** @} */

/** @addtogroup themes
 * @{ */

/** Switch to a built-in theme by name, from the next frame (swan redraws
 * straight away). Returns false, and changes nothing, if there's no such
 * theme. */
bool sw_set_theme(sw_ui *ui, const char *name);

/** Switch to a theme of your own, which must last as long as it is used. */
void sw_set_custom_theme(sw_ui *ui, const sw_theme *theme);

/** The current theme's name, or "custom" for one without a name. It may be the
 * desktop's, which needn't be built in, so don't keep the pointer. */
const char *sw_theme_name(sw_ui *ui);

/** The built-in themes' names, from 0, then NULL: for a theme picker. */
const char *sw_theme_at(int index);

/** A built-in theme, for its colours, or NULL if there is no such theme. */
const sw_theme *sw_theme_find(const char *name);

/** Read a theme from an Omarchy colors.toml. If it can't be done it prints why
 * and returns false, and theme is as it was. A theme that was read has no name
 * until you give it one. */
bool sw_theme_load(sw_theme *theme, const char *path);
/** Write an Omarchy colors.toml that has all of a theme in it. If it can't be
 * done it prints why and returns false. Requires a radius from 0 to 255. */
bool sw_theme_save(const sw_theme *theme, const char *path);

/** Switch to the next built-in theme, after the last one back to the first,
 * and from a custom theme to the first. Returns its name. For a button:
 *
 *     if (sw_btn(ui, sw_theme_name(ui))) sw_next_theme(ui); */
const char *sw_next_theme(sw_ui *ui);

/** Switch to the previous built-in theme, before the first one to the last, and
 * from a custom theme to the last. Returns its name. */
const char *sw_prev_theme(sw_ui *ui);

/** @} */

/** @defgroup system Linux metrics: CPU, memory, network, battery, volume
 *
 * Also temperature, disks, brightness and processes. Their names start with
 * sw_sys_. They are synchronous readers, except that the volume has a thread of
 * its own. Zero-initialize state and reuse it across calls. All percentages are
 * 0..100 unless noted. Memory sizes are in KiB.
 * @{ */

/** How busy a CPU is. */
struct sw_sys_cpu {
    float percent;
    bool ready; /**< false until two comparable readings */
    unsigned long long busy, total;
};
/** Read how busy all of the CPU is, since the last call. */
bool sw_sys_read_cpu(struct sw_sys_cpu *cpu);

/** Read how busy each core is, since the last call. Indexed by logical CPU
 * number. Returns required capacity, or 0 on error. Pass NULL, 0 to size.
 * Absent CPUs have zero counters and ready=false. */
size_t sw_sys_read_cores(struct sw_sys_cpu *cores, size_t capacity);

/** Memory and swap. */
struct sw_sys_memory {
    unsigned long long total_kib, available_kib, used_kib, swap_total_kib,
        swap_used_kib;
    float percent;
};
/** Read how much memory and swap is used. */
bool sw_sys_read_memory(struct sw_sys_memory *memory);

/** The last reading of a network or disk, from which the next one's rates
 * follow. */
struct sw_sys_io_sample {
    char name[256];
    double time; /**< in seconds, on a clock that only goes forward */
    unsigned long long in_bytes, out_bytes;
};
/** How fast a network interface receives and sends. */
struct sw_sys_network {
    double rx_bytes_per_second, tx_bytes_per_second;
    bool ready;
    struct sw_sys_io_sample sample;
};
/** Read how fast an interface receives and sends, since the last call. Rates
 * use monotonic elapsed time. Keep a separate zero-initialized struct per
 * device. A new name or decreasing counter resets ready. */
bool sw_sys_read_network(struct sw_sys_network *network,
                         const char *interface_name);

/** The interface that the default route uses, such as "wlan0". False when
 * offline, with an empty name. 16 bytes are enough. It changes as cables and
 * networks come and go, so ask again each time. */
bool sw_sys_default_interface(char *name, size_t size);

/** A Wi-Fi network and its signal. */
struct sw_sys_wifi {
    char ssid[33]; /**< the network's name, as it is sent: usually UTF-8 */
    int dbm;       /**< signal: -50 is strong and -80 weak; 0 if unknown */
};
/** Read which Wi-Fi network an interface is on. False if the interface has no
 * Wi-Fi, or isn't connected. */
bool sw_sys_read_wifi(struct sw_sys_wifi *wifi, const char *interface_name);

/** How fast a disk reads and writes. */
struct sw_sys_disk_io {
    double read_bytes_per_second, write_bytes_per_second;
    bool ready;
    struct sw_sys_io_sample sample;
};
/** Read how fast a disk reads and writes, since the last call. device is a
 * Linux block device name, such as "nvme0n1". Otherwise as sw_sys_read_network.
 */
bool sw_sys_read_disk_io(struct sw_sys_disk_io *io, const char *device);

/** The space on a filesystem. */
struct sw_sys_disk {
    unsigned long long total_bytes, used_bytes, available_bytes;
    float percent; /**< used / (used + available), excluding reserved space */
};
/** Read how full a filesystem is, from any path on it. Remote mounts can block.
 */
bool sw_sys_read_disk(struct sw_sys_disk *disk, const char *path);

/** Read a temperature. path is a millidegree sensor, such as
 * /sys/class/hwmon/hwmon2/temp1_input. */
bool sw_sys_read_temperature(float *celsius, const char *path);
/** Find the CPU's sensor and give its path, for sw_sys_read_temperature. False
 * if there is none. Look once, in start. Don't save it, as the number in it can
 * differ after a restart. */
bool sw_sys_find_cpu_temperature(char *path, size_t size);

/** Read the brightness of a laptop's screen. False if there is no backlight, as
 * on a desktop. sw_io_watch_devices(io, "backlight", fn) tells of changes. */
bool sw_sys_read_brightness(float *percent);
/** Ask systemd to change the brightness, without waiting for an answer. At
 * least 1, as 0 turns some screens off. False if it couldn't ask. */
bool sw_sys_set_brightness(float percent);

/** The battery, and whether external power is connected. */
struct sw_sys_battery_info {
    int percent; /**< -1 if unavailable */
    /** All false when plugged in but holding, such as at a charge limit. */
    bool charging, full, discharging;
    bool plugged; /**< external power is connected, battery or not */
    float watts;  /**< going in or out of the battery; 0 if unknown */
    /** Until empty, or full while charging, at this rate. -1 if unknown, or
     * if it is doing neither. */
    int minutes;
};
/** Read the first readable system battery. False without one, but plugged is
 * still set.
 */
bool sw_sys_read_battery(struct sw_sys_battery_info *battery);

/** Follow the volume of the default output, from PulseAudio or PipeWire. Open
 * it once, in start, and read it each time the descriptor says that it changed:
 *
 *     static bool volume_changed(sw_io *io, void *data, ptrdiff_t n)
 *     {
 *       struct state *s = data;
 *       if (n <= 0)
 *         return false;
 *       sw_sys_read_volume(&s->volume);
 *       sw_io_read(io, s->sound, &s->news, sizeof s->news, volume_changed);
 *       return true;
 *     }
 *
 *     s->sound = sw_sys_open_volume();
 *     if (s->sound >= 0)
 *       sw_io_read(io, s->sound, &s->news, sizeof s->news, volume_changed);
 *
 * news is a uint64_t: the descriptor is an eventfd, and several changes come
 * as one. It stays open until the program ends, so don't close it.
 *
 * -1 if libpulse isn't installed. It is only loaded here, so apps don't link
 * it. A sound server can start later, or restart. */
int sw_sys_open_volume(void);
/** The volume of the default output. */
struct sw_sys_volume {
    int percent; /**< of the loudest channel; over 100 is amplified */
    bool muted;
    bool headphones; /**< as far as the names of the output tell */
};
/** Read the volume as last heard, without waiting. False if there is no output,
 * or not yet: the first change comes a moment after opening. */
bool sw_sys_read_volume(struct sw_sys_volume *volume);
/** Set the volume, from 0 to 100. Channels keep their balance.
 * sw_sys_read_volume gives it at once, so several steps in a row add up. */
void sw_sys_set_volume(int percent);
/** Mute or unmute the default output. */
void sw_sys_set_muted(bool muted);

/** The computer's name and kernel. */
struct sw_sys_host {
    char hostname[256];
    char kernel[256]; /**< sysname and release */
};
/** Read the computer's name and kernel. */
bool sw_sys_read_host(struct sw_sys_host *host);

/** How long the computer has been on, and its load. */
struct sw_sys_uptime {
    long seconds;
    double load[3]; /**< 1, 5 and 15 minute averages */
    int cores;
};
/** Read how long the computer has been on, and its load. */
bool sw_sys_read_uptime(struct sw_sys_uptime *uptime);

/** A process. */
struct sw_sys_process {
    char pid[16], name[64]; /**< decimal PID and escaped command name */
    double cpu; /**< percent of one CPU, -1 until sampled, can exceed 100 */
    unsigned long long rss_kib;
    unsigned long pss_kib;
    bool has_pss;
    unsigned pss_age; /**< table reads since last attempt, UINT_MAX if never */
    unsigned long long ticks, start;
};
/** All processes. */
struct sw_sys_processes {
    /** Sortable, valid until next read or free. */
    struct sw_sys_process *items;
    size_t count;
    /** Private storage. Do not copy a live table. */
    struct sw_sys_process *spare;
    size_t capacity, spare_capacity;
    long sampled;
};
/** Read the table of processes. Skips inaccessible or vanished ones. False for
 * an incomplete scan. */
bool sw_sys_read_processes(struct sw_sys_processes *table);
/** Read the memory of one process more precisely (PSS). Expensive. Updates
 * has_pss, pss_kib and pss_age. */
bool sw_sys_read_pss(struct sw_sys_process *process);
/** Free a table of processes. */
void sw_sys_free_processes(struct sw_sys_processes *table);

/** @} */

/** @cond */
/* Everything below is how the names above work. Apps don't need it. The
 * _with functions take the styles as an array and a count, for languages
 * that can't use C macros; sw_div_begin_with pairs with sw_div_end. */

enum sw__style_kind {
    SW__END,
    SW__BUNDLE,       /* count styles at list[1] */
    SW__BUNDLE_START, /* list[0], to catch a list that is gone */
    SW__DIR,
    SW__GRID,
    SW__W,
    SW__H,
    SW__W_FULL,
    SW__H_FULL,
    SW__P,
    SW__PX,
    SW__PY,
    SW__GAP,
    SW__GROW,
    SW__FLEX_1,
    SW__JUSTIFY,
    SW__ITEMS,
    SW__BG,
    SW__TEXT,
    SW__INTENT,
    SW__ROUNDED,
    SW__BOLD,
    SW__TEXT_SIZE,
    SW__SIZE,
    SW__VARIANT,
    SW__TEXT_ALIGN,
    SW__CACHE,
    SW__DOTTED,
    SW__FILLED,
    SW__DISABLED,
    SW__OVERFLOW_Y_AUTO,
    SW__AUTOFOCUS,
    SW__DEBOUNCE,
    SW__TRUNCATE,
    SW__NOWRAP,
    SW__FIELD_SIZING,
    SW__TAB_SIZE,
    SW__SCROLL_INTO_VIEW,
    SW__POINTER,
    SW__PRESS,
    SW__ID,
    SW__W_AUTO,
    SW__H_AUTO,
    SW__ICON,  /* id is the path */
    SW__ARRAY, /* count styles at list[0] */
    SW__ABSOLUTE,
    SW__LEFT, /* these four in the order of LAYOUT_LEFT */
    SW__TOP,
    SW__RIGHT,
    SW__BOTTOM,
    SW__INSET,
    SW__BG_OPACITY,
    SW__MIN_W,
    SW__MAX_W,
    SW__MIN_H,
    SW__MAX_H,
    SW__FLEX_WRAP,
    SW__COL_SPAN,
    SW__ROW_SPAN,
    SW__INVISIBLE,
    SW__TEXT_FIT,
    SW__TITLE,
    SW__ROUNDED_L,
    SW__ROUNDED_R,
    SW__ROUNDED_T,
    SW__ROUNDED_B,
    SW__HOVER_BG,
    SW__HOVER_TEXT,
};

static inline sw_style sw__style(enum sw__style_kind kind, float value) {
    return (sw_style){ .kind = (unsigned short)kind, .value = value };
}

/* name takes a number: name(n) is n times unit in pixels. */
#define SW__NUMBER(name, k, unit)                                              \
    static inline sw_style sw__##name(float n) {                               \
        return sw__style(k, (unit) * n);                                       \
    }
SW__NUMBER(w, SW__W, 4)
SW__NUMBER(h, SW__H, 4)
SW__NUMBER(min_w, SW__MIN_W, 4)
SW__NUMBER(max_w, SW__MAX_W, 4)
SW__NUMBER(min_h, SW__MIN_H, 4)
SW__NUMBER(max_h, SW__MAX_H, 4)
SW__NUMBER(p, SW__P, 4)
SW__NUMBER(px, SW__PX, 4)
SW__NUMBER(py, SW__PY, 4)
SW__NUMBER(gap, SW__GAP, 4)
SW__NUMBER(w_px, SW__W, 1)
SW__NUMBER(h_px, SW__H, 1)
SW__NUMBER(min_w_px, SW__MIN_W, 1)
SW__NUMBER(max_w_px, SW__MAX_W, 1)
SW__NUMBER(min_h_px, SW__MIN_H, 1)
SW__NUMBER(max_h_px, SW__MAX_H, 1)
SW__NUMBER(p_px, SW__P, 1)
SW__NUMBER(px_px, SW__PX, 1)
SW__NUMBER(py_px, SW__PY, 1)
SW__NUMBER(gap_px, SW__GAP, 1)
SW__NUMBER(grow, SW__GROW, 1)
SW__NUMBER(text_px, SW__TEXT_SIZE, 1)
SW__NUMBER(rounded_px, SW__ROUNDED, 1)
SW__NUMBER(rounded_l_px, SW__ROUNDED_L, 1)
SW__NUMBER(rounded_r_px, SW__ROUNDED_R, 1)
SW__NUMBER(rounded_t_px, SW__ROUNDED_T, 1)
SW__NUMBER(rounded_b_px, SW__ROUNDED_B, 1)
SW__NUMBER(left, SW__LEFT, 4)
SW__NUMBER(top, SW__TOP, 4)
SW__NUMBER(right, SW__RIGHT, 4)
SW__NUMBER(bottom, SW__BOTTOM, 4)
SW__NUMBER(inset, SW__INSET, 4)
SW__NUMBER(left_px, SW__LEFT, 1)
SW__NUMBER(top_px, SW__TOP, 1)
SW__NUMBER(right_px, SW__RIGHT, 1)
SW__NUMBER(bottom_px, SW__BOTTOM, 1)
SW__NUMBER(inset_px, SW__INSET, 1)
SW__NUMBER(bg_opacity, SW__BG_OPACITY, 1)

static inline sw_style sw__grid_cols(int n) {
    return sw__style(SW__GRID, (float)n);
}
static inline sw_style sw__col_span(int n) {
    return sw__style(SW__COL_SPAN, (float)n);
}
static inline sw_style sw__row_span(int n) {
    return sw__style(SW__ROW_SPAN, (float)n);
}
static inline sw_style sw__bg_color(sw_color color) {
    return sw__style(SW__BG, (float)color);
}
static inline sw_style sw__text_color(sw_color color) {
    return sw__style(SW__TEXT, (float)color);
}
static inline sw_style sw__disabled(bool condition) {
    return sw__style(SW__DISABLED, condition ? 1 : 0);
}
static inline sw_style sw__invisible(bool condition) {
    return sw__style(SW__INVISIBLE, condition ? 1 : 0);
}
static inline sw_style sw__scroll_into_view(bool condition) {
    return sw__style(SW__SCROLL_INTO_VIEW, condition ? 1 : 0);
}
static inline sw_style sw__pointer(sw_pointer *p) {
    return (sw_style){ .kind = SW__POINTER, .pointer = p };
}
static inline sw_style sw__press(sw_pointer *p) {
    return (sw_style){ .kind = SW__PRESS, .pointer = p };
}
static inline sw_style sw__debounce(int ms) {
    return (sw_style){ .kind = SW__DEBOUNCE, .ms = ms };
}
static inline sw_style sw__tab_size(int n) {
    return sw__style(SW__TAB_SIZE, (float)n);
}
static inline sw_style sw__id(const char *id) {
    return (sw_style){ .kind = SW__ID, .id = id };
}
static inline sw_style sw__title(const char *title) {
    return (sw_style){ .kind = SW__TITLE, .id = title };
}
static inline sw_style sw__icon(const char *icon) {
    return (sw_style){ .kind = SW__ICON, .id = icon };
}
static inline sw_style sw__array(const sw_style *styles, int count) {
    return (sw_style){ .kind = SW__ARRAY,
                       .count = (unsigned short)count,
                       .list = styles };
}
static inline sw_style sw__cache(uint32_t version) {
    return (sw_style){ .kind = SW__CACHE, .version = version };
}

/* A fixed style, as an initializer. */
#define SW__IS(k, v) { .kind = (k), .value = (v) }
#define SW__ROLE_STYLES(k)                                                     \
    .primary = SW__IS(k, SW_PRIMARY),                                          \
    .primary_content = SW__IS(k, SW_PRIMARY_CONTENT),                          \
    .secondary = SW__IS(k, SW_SECONDARY),                                      \
    .secondary_content = SW__IS(k, SW_SECONDARY_CONTENT),                      \
    .accent = SW__IS(k, SW_ACCENT),                                            \
    .accent_content = SW__IS(k, SW_ACCENT_CONTENT),                            \
    .neutral = SW__IS(k, SW_NEUTRAL),                                          \
    .neutral_content = SW__IS(k, SW_NEUTRAL_CONTENT),                          \
    .base_100 = SW__IS(k, SW_BASE_100), .base_200 = SW__IS(k, SW_BASE_200),    \
    .base_300 = SW__IS(k, SW_BASE_300),                                        \
    .base_content = SW__IS(k, SW_BASE_CONTENT), .info = SW__IS(k, SW_INFO),    \
    .info_content = SW__IS(k, SW_INFO_CONTENT),                                \
    .success = SW__IS(k, SW_SUCCESS),                                          \
    .success_content = SW__IS(k, SW_SUCCESS_CONTENT),                          \
    .warning = SW__IS(k, SW_WARNING),                                          \
    .warning_content = SW__IS(k, SW_WARNING_CONTENT),                          \
    .error = SW__IS(k, SW_ERROR),                                              \
    .error_content = SW__IS(k, SW_ERROR_CONTENT), .muted = SW__IS(k, SW_MUTED)

#define SW__ROUNDED_STYLES(k, px_fn)                                           \
    { .none = SW__IS(k, 0),                                                    \
      .xs = SW__IS(k, 2),                                                      \
      .sm = SW__IS(k, 4),                                                      \
      .md = SW__IS(k, 6),                                                      \
      .lg = SW__IS(k, 8),                                                      \
      .xl = SW__IS(k, 12),                                                     \
      ._2xl = SW__IS(k, 16),                                                   \
      ._3xl = SW__IS(k, 24),                                                   \
      ._4xl = SW__IS(k, 32),                                                   \
      .full = SW__IS(k, 9999),                                                 \
      .px = px_fn }

static const struct sw__styles sw_s SW__UNUSED = {
    .flex_row = SW__IS(SW__DIR, 1),
    .flex_col = SW__IS(SW__DIR, 0),
    .flex_wrap = SW__IS(SW__FLEX_WRAP, 1),
    .grid_cols = sw__grid_cols,
    .col_span = sw__col_span,
    .row_span = sw__row_span,
    .w = sw__w,
    .h = sw__h,
    .w_px = sw__w_px,
    .h_px = sw__h_px,
    .w_full = SW__IS(SW__W_FULL, 0),
    .h_full = SW__IS(SW__H_FULL, 0),
    .w_auto = SW__IS(SW__W_AUTO, 0),
    .h_auto = SW__IS(SW__H_AUTO, 0),
    .min_w = sw__min_w,
    .max_w = sw__max_w,
    .min_w_px = sw__min_w_px,
    .max_w_px = sw__max_w_px,
    .min_h = sw__min_h,
    .max_h = sw__max_h,
    .min_h_px = sw__min_h_px,
    .max_h_px = sw__max_h_px,
    .p = sw__p,
    .px = sw__px,
    .py = sw__py,
    .p_px = sw__p_px,
    .px_px = sw__px_px,
    .py_px = sw__py_px,
    .gap = sw__gap,
    .gap_px = sw__gap_px,
    .grow = sw__grow,
    .flex_1 = SW__IS(SW__FLEX_1, 1),
    .justify = { .start = SW__IS(SW__JUSTIFY, 0),
                 .center = SW__IS(SW__JUSTIFY, 1),
                 .end = SW__IS(SW__JUSTIFY, 2),
                 .between = SW__IS(SW__JUSTIFY, 3) },
    .items = { .start = SW__IS(SW__ITEMS, 0),
               .center = SW__IS(SW__ITEMS, 1),
               .end = SW__IS(SW__ITEMS, 2),
               .stretch = SW__IS(SW__ITEMS, 4),
               .baseline = SW__IS(SW__ITEMS, 5) },
    .absolute = SW__IS(SW__ABSOLUTE, 1),
    .inset = sw__inset,
    .inset_px = sw__inset_px,
    .top = sw__top,
    .top_px = sw__top_px,
    .right = sw__right,
    .right_px = sw__right_px,
    .bottom = sw__bottom,
    .bottom_px = sw__bottom_px,
    .left = sw__left,
    .left_px = sw__left_px,
    .overflow_y_auto = SW__IS(SW__OVERFLOW_Y_AUTO, 1),
    .scroll_into_view = sw__scroll_into_view,
    .pointer = sw__pointer,
    .press = sw__press,
    .id = sw__id,
    .icon = sw__icon,
    .title = sw__title,
    .bg = { SW__ROLE_STYLES(SW__BG), .transparent = SW__IS(SW__BG, -1) },
    .bg_color = sw__bg_color,
    .bg_opacity = sw__bg_opacity,
    .text_color = sw__text_color,
    .text = { .xs = SW__IS(SW__TEXT_SIZE, 12),
              .sm = SW__IS(SW__TEXT_SIZE, 14),
              .base = SW__IS(SW__TEXT_SIZE, 16),
              .lg = SW__IS(SW__TEXT_SIZE, 18),
              .xl = SW__IS(SW__TEXT_SIZE, 20),
              ._2xl = SW__IS(SW__TEXT_SIZE, 24),
              ._3xl = SW__IS(SW__TEXT_SIZE, 30),
              ._4xl = SW__IS(SW__TEXT_SIZE, 36),
              ._5xl = SW__IS(SW__TEXT_SIZE, 48),
              ._6xl = SW__IS(SW__TEXT_SIZE, 60),
              ._7xl = SW__IS(SW__TEXT_SIZE, 72),
              ._8xl = SW__IS(SW__TEXT_SIZE, 96),
              ._9xl = SW__IS(SW__TEXT_SIZE, 128),
              .px = sw__text_px,
              .fit = SW__IS(SW__TEXT_FIT, 1),
              .left = SW__IS(SW__TEXT_ALIGN, 1),
              .center = SW__IS(SW__TEXT_ALIGN, 2),
              .right = SW__IS(SW__TEXT_ALIGN, 3),
              SW__ROLE_STYLES(SW__TEXT) },
    .font = { .bold = SW__IS(SW__BOLD, 1) },
    .hover = { .bg = { SW__ROLE_STYLES(SW__HOVER_BG),
                       .transparent = SW__IS(SW__HOVER_BG, -1) },
               .text = { SW__ROLE_STYLES(SW__HOVER_TEXT) } },
    .rounded = SW__ROUNDED_STYLES(SW__ROUNDED, sw__rounded_px),
    .rounded_l = SW__ROUNDED_STYLES(SW__ROUNDED_L, sw__rounded_l_px),
    .rounded_r = SW__ROUNDED_STYLES(SW__ROUNDED_R, sw__rounded_r_px),
    .rounded_t = SW__ROUNDED_STYLES(SW__ROUNDED_T, sw__rounded_t_px),
    .rounded_b = SW__ROUNDED_STYLES(SW__ROUNDED_B, sw__rounded_b_px),
    .primary = SW__IS(SW__INTENT, SW_PRIMARY),
    .secondary = SW__IS(SW__INTENT, SW_SECONDARY),
    .accent = SW__IS(SW__INTENT, SW_ACCENT),
    .info = SW__IS(SW__INTENT, SW_INFO),
    .success = SW__IS(SW__INTENT, SW_SUCCESS),
    .warning = SW__IS(SW__INTENT, SW_WARNING),
    .error = SW__IS(SW__INTENT, SW_ERROR),
    .outline = SW__IS(SW__VARIANT, 1),
    .ghost = SW__IS(SW__VARIANT, 2),
    .disabled = sw__disabled,
    .invisible = sw__invisible,
    .sm = SW__IS(SW__SIZE, 0),
    .lg = SW__IS(SW__SIZE, 2),
    .truncate = SW__IS(SW__TRUNCATE, 1),
    .whitespace_nowrap = SW__IS(SW__NOWRAP, 1),
    .autofocus = SW__IS(SW__AUTOFOCUS, 1),
    .field_sizing_content = SW__IS(SW__FIELD_SIZING, 1),
    .tab_size = sw__tab_size,
    .debounce = sw__debounce,
    .dotted = SW__IS(SW__DOTTED, 1),
    .filled = SW__IS(SW__FILLED, 1),
    .cache = sw__cache,
};

#define SW__STRINGIFY2(x) #x
#define SW__STRINGIFY(x) SW__STRINGIFY2(x)
#define SW__SITE __FILE__ ":" SW__STRINGIFY(__LINE__)
bool sw_input_at(const char *site, sw_ui *ui, char *text, size_t capacity,
                 const sw_style *styles, int count);
bool sw_textarea_at(const char *site, sw_ui *ui, char *text, size_t capacity,
                    const sw_style *styles, int count);
bool sw_input_with(sw_ui *ui, char *text, size_t capacity,
                   const sw_style *styles, int count);
void sw_div_begin_at(const char *site, sw_ui *ui, const sw_style *styles,
                     int count);
bool sw_btn_at(const char *site, sw_ui *ui, const char *text,
               const sw_style *styles, int count);

/* Direct _with calls share one site per kind. Use key scopes for dynamic items.
 */
void sw_div_begin_with(sw_ui *ui, const sw_style *styles, int count);
void sw_label_with(sw_ui *ui, const char *text, const sw_style *styles,
                   int count);
bool sw_range_at(const char *site, sw_ui *ui, int *value,
                 const sw_style *styles, int count);
sw_rect sw_space_at(const char *site, sw_ui *ui, int w, int h,
                    const sw_style *styles, int count);
bool sw_btn_with(sw_ui *ui, const char *text, const sw_style *styles,
                 int count);
void sw_text_in_with(sw_ui *ui, sw_rect r, const char *text,
                     const uint32_t *argb, const sw_style *styles, int count);
sw_rect sw_text_size_with(sw_ui *ui, const char *text, const sw_style *styles,
                          int count);
void sw_progress_with(sw_ui *ui, float percent, const sw_style *styles,
                      int count);
void sw_custom_with(sw_ui *ui, const sw_drawing *drawing,
                    const sw_style *styles, int count);

/* How shaders reach the screen: a custom drawing on a Wayland surface of its
 * own, below the window and seen through a hole in it, so scroll views clip it
 * and widgets can cover it. present draws opaque pixels at the given physical
 * size, blended over background, or returns false for the drawing's paint to do
 * it. paint also does screenshots, drawings in a sw_clip, and those over
 * anything but one plain colour, such as the clear part of a transparent
 * window. If moves says so, present runs every frame, without the app's draw.
 * present can keep things in state, and set release to free them. There is one
 * backend for each app; shutdown runs after every release, and in screenshots
 * too. */
typedef struct sw_surface sw_surface;
struct sw_surface {
    struct wl_display *display;
    struct wl_surface *surface;
    int width, height;
    uint32_t background; /* 0xffRRGGBB */
    float seconds;       /* sw_time for this frame */
    void *state;
    void (*release)(sw_surface *);
};
typedef struct sw_surface_backend {
    bool (*available)(struct wl_display *);
    bool (*present)(sw_surface *, const void *data, size_t bytes);
    void (*shutdown)(void);
    /* Optional: whether this drawing changes with time, so it is shown
     * again every frame while it is in view. */
    bool (*moves)(const void *data);
} sw_surface_backend;
void sw_surface_with(sw_ui *ui, const sw_drawing *drawing,
                     const sw_surface_backend *backend, const sw_style *styles,
                     int count);

bool sw_checkbox_at(const char *site, sw_ui *ui, const char *text, bool *on,
                    const sw_style *styles, int count);
bool sw_radio_at(const char *site, sw_ui *ui, const char *text, int *value,
                 int choice, const sw_style *styles, int count);
bool sw_toggle_at(const char *site, sw_ui *ui, const char *text, bool *on,
                  const sw_style *styles, int count);
bool sw_tabs_at(const char *site, sw_ui *ui, const char *const *names,
                int count, int *current, const sw_style *styles,
                int style_count);
bool sw_collapse_at(const char *site, sw_ui *ui, const char *text, bool *open,
                    const sw_style *styles, int count);
bool sw_stepper_at(const char *site, sw_ui *ui, int *value, int min, int max,
                   int step, const sw_style *styles, int count);
bool sw_pad_at(const char *site, sw_ui *ui, float *x, float *y,
               const sw_style *styles, int count);
void sw_icon_with(sw_ui *ui, const char *icon, const sw_style *styles,
                  int count);
/* What a sw_img shows: the file at path, or the one in memory from data to end,
 * which must stay there. */
typedef struct sw_image {
    const char *path;
    const unsigned char *data, *end;
} sw_image;
void sw_img_with(sw_ui *ui, sw_image image, const sw_style *styles, int count);
void sw_badge_with(sw_ui *ui, const char *text, const sw_style *styles,
                   int count);
void sw_alert_with(sw_ui *ui, const char *text, const sw_style *styles,
                   int count);
void sw_divider_with(sw_ui *ui, const char *text, const sw_style *styles,
                     int count);
void sw_stat_with(sw_ui *ui, const char *title, const char *value,
                  const char *more, const sw_style *styles, int count);
void sw_radial_progress_with(sw_ui *ui, float percent, const sw_style *styles,
                             int count);
void sw_graph_with(sw_ui *ui, const float *values, int count,
                   const sw_style *styles, int style_count);
void sw_waveform_with(sw_ui *ui, const float *samples, int count,
                      const sw_style *styles, int style_count);

/* The styles as an array and a count. The leading { .kind = SW__END } lets
 * the list be empty in strict C11; the extra comma from SW__CALL is fine
 * in an initializer. sizeof doesn't evaluate, so each style runs once. */
#define SW__LIST(...)                                                          \
    (const sw_style[]){ { .kind = SW__END }, __VA_ARGS__ } + 1,                \
        (int)(sizeof((const sw_style[]){ { .kind = SW__END }, __VA_ARGS__ }) / \
              sizeof(sw_style)) -                                              \
            1
#define SW__INPUT(site, ui, text, cap, ...)                                    \
    sw_input_at((site), (ui), (text), (cap), SW__LIST(__VA_ARGS__))
#define SW__TEXTAREA(site, ui, text, cap, ...)                                 \
    sw_textarea_at((site), (ui), (text), (cap), SW__LIST(__VA_ARGS__))
#define SW__SPACE(site, ui, w, h, ...)                                         \
    sw_space_at((site), (ui), (w), (h), SW__LIST(__VA_ARGS__))
#define SW__TEXT_IN(ui, r, text, ...)                                          \
    sw_text_in_with((ui), (r), (text), NULL, SW__LIST(__VA_ARGS__))
#define SW__TEXT_IN_ARGB(ui, r, text, argb, ...)                               \
    sw_text_in_with((ui), (r), (text), &(const uint32_t){ (argb) },            \
                    SW__LIST(__VA_ARGS__))
/* A path, or the name in a SW_IMAGE. */
#define SW__IMG(ui, x, ...)                                                    \
    sw_img_with((ui),                                                          \
                _Generic((x),                                                  \
                    sw_image: (x),                                             \
                    default: sw__path_image(                                   \
                             _Generic((x), sw_image: "", default: (x)))),      \
                SW__LIST(__VA_ARGS__))
static inline sw_image sw__path_image(const char *path) {
    return (sw_image){ .path = path };
}
/* What follows a shader's name may be a pointer to its struct, or already a
 * style. sw_shader adds SW__NO_STYLE to the end, so there is always one. */
#define SW__NO_STYLE SW_STYLE()
#define SW__DATA(x) _Generic((x), sw_style: NULL, default: (x))
#define SW__DATA_SIZE(x)                                                       \
    _Generic((x),                                                              \
        sw_style: 0,                                                           \
        default: sizeof *_Generic((x), sw_style: "", default: (x)))
#define SW__DATA_STYLE(x) _Generic((x), sw_style: (x), default: SW__NO_STYLE)
#define SW__DRAW_SHADER(ui, program, x, ...)                                   \
    sw_shader_##program##_draw((ui), -1.0f, 0, SW__DATA(x), SW__DATA_SIZE(x),  \
                               SW__LIST(SW__DATA_STYLE(x), __VA_ARGS__))
#define SW__DRAW_SHADER_AT(ui, program, seconds, x, ...)                       \
    sw_shader_##program##_draw((ui), (seconds), 0, SW__DATA(x),                \
                               SW__DATA_SIZE(x),                               \
                               SW__LIST(SW__DATA_STYLE(x), __VA_ARGS__))
#define SW__DRAW_PARTICLES(ui, program, steps, data, ...)                      \
    sw_shader_##program##_draw((ui), -1.0f, (steps), (data), sizeof *(data),   \
                               SW__LIST(__VA_ARGS__))
#define SW__FIRST(first, ...) first
#define SW__CALL2(fn, ui, a, ...) fn((ui), (a), SW__LIST(__VA_ARGS__))
#define SW__CALL3(fn, ui, a, b, ...) fn((ui), (a), (b), SW__LIST(__VA_ARGS__))
#define SW__CALL4(fn, ui, a, b, c, ...)                                        \
    fn((ui), (a), (b), (c), SW__LIST(__VA_ARGS__))
#define SW__CALL5(fn, ui, a, b, c, d, ...)                                     \
    fn((ui), (a), (b), (c), (d), SW__LIST(__VA_ARGS__))
#define SW__CALL6(fn, ui, a, b, c, d, e, ...)                                  \
    fn((ui), (a), (b), (c), (d), (e), SW__LIST(__VA_ARGS__))
/* The once variable is named after the line, so nested blocks don't shadow
 * each other. */
#define SW__ONCE SW__JOIN(sw__once_, __LINE__)

/* sw_clip's arguments. As a struct, the radius can be left out, and a
 * rectangle can be written in place: commas would split a macro's arguments. */
struct sw__clip {
    sw_ui *ui;
    sw_rect r;
    int radius;
};
static inline sw_ui *sw__clip_open(struct sw__clip clip) {
    sw_clip_begin(clip.ui, clip.r, clip.radius);
    return clip.ui;
}

/* What a control is and its state, for swan agent: builds with sw_run_shot get
 * these, which make the control and note it. */
bool sw_shot_btn_at(const char *site, sw_ui *ui, const char *text,
                    const sw_style *styles, int count);
bool sw_shot_range_at(const char *site, sw_ui *ui, int *value,
                      const sw_style *styles, int count);
bool sw_shot_checkbox_at(const char *site, sw_ui *ui, const char *text,
                         bool *on, const sw_style *styles, int count);
bool sw_shot_radio_at(const char *site, sw_ui *ui, const char *text, int *value,
                      int choice, const sw_style *styles, int count);
bool sw_shot_toggle_at(const char *site, sw_ui *ui, const char *text, bool *on,
                       const sw_style *styles, int count);
bool sw_shot_tabs_at(const char *site, sw_ui *ui, const char *const *names,
                     int count, int *current, const sw_style *styles,
                     int style_count);
bool sw_shot_collapse_at(const char *site, sw_ui *ui, const char *text,
                         bool *open, const sw_style *styles, int count);
bool sw_shot_stepper_at(const char *site, sw_ui *ui, int *value, int min,
                        int max, int step, const sw_style *styles, int count);
bool sw_shot_pad_at(const char *site, sw_ui *ui, float *x, float *y,
                    const sw_style *styles, int count);
#define SW__SHOT_sw_run_shot 1
#if SW__JOIN(SW__SHOT_, sw_run)
#define sw_btn_at sw_shot_btn_at
#define sw_range_at sw_shot_range_at
#define sw_checkbox_at sw_shot_checkbox_at
#define sw_radio_at sw_shot_radio_at
#define sw_toggle_at sw_shot_toggle_at
#define sw_tabs_at sw_shot_tabs_at
#define sw_collapse_at sw_shot_collapse_at
#define sw_stepper_at sw_shot_stepper_at
#define sw_pad_at sw_shot_pad_at
#endif
/** @endcond */

#endif
