// The vocabulary: every sw_s style, sw_c role and sw_ call, with
// its help text. The parser, completion and reference all read these tables.
// guide: false marks names the field guide doesn't have.
const unit = (k) => ({ args: 1, make: (n) => [{ k, v: 4 * n }] });
const pixels = (k) => ({ args: 1, make: (n) => [{ k, v: n }] });
const value = (k, v) => ({ make: () => [{ k, v }] });
// Button colours, like btn-primary. Only sw_btn takes them.
const colour = (name) => ({ make: () => [{ k: "intent", name, v: ROLES.indexOf(name) }] });
const help = (style, text, guide = true) => ({ ...style, text, guide });
const roles = (k, text) => Object.fromEntries(ROLES.map((name, v) => [name, { ...help(value(k, v), text, false), role: true }]));

const STYLES = {
	flex_row: help(value("dir", ROW), "Put children side by side", false),
	flex_col: help(value("dir", COL), "Stack children (the default)", false),
	grid_cols: help(pixels("grid"), "Equal columns, filled row by row", false),
	p: help(unit("p"), "Padding on all sides; p(4) is 16 px"),
	px: help(unit("px"), "Padding left and right"),
	py: help(unit("py"), "Padding top and bottom"),
	gap: help(unit("gap"), "Space between children; 8 px by default"),
	w: help(unit("w"), "Width; w(24) is 96 px"),
	h: help(unit("h"), "Height; h(8) is 32 px"),
	w_full: help(value("w_full"), "Fill the available width"),
	h_full: help(value("h_full"), "Fill the available height", false),
	grow: help(pixels("grow"), "Share the spare room in proportion to n", false),
	flex_1: help(value("flex_1"), "Equal shares, but never smaller than the contents", false),
	justify: {
		start: help(value("justify", START), "Pack at the main axis start", false),
		center: help(value("justify", CENTER), "Pack in the middle of the main axis", false),
		end: help(value("justify", END), "Pack at the main axis end"),
		between: help(value("justify", BETWEEN), "Spread out along the main axis", false),
	},
	items: {
		start: help(value("items", START), "Align to the cross axis start", false),
		center: help(value("items", CENTER), "Centre on the cross axis", false),
		end: help(value("items", END), "Align to the cross axis end", false),
		stretch: help(value("items", STRETCH), "Fill the cross axis (the default)", false),
	},
	bg: roles("bg", "Background"),
	bg_color: help({ args: 1, color: true, make: (c) => [{ k: "bg", v: c }] }, "Background from a colour in a variable", false),
	text: {
		xs: help(value("size", 12), "12 px text", false),
		sm: help(value("size", 14), "14 px text (the default)", false),
		base: help(value("size", 16), "16 px text", false),
		lg: help(value("size", 18), "18 px text", false),
		xl: help(value("size", 20), "20 px text", false),
		_2xl: help(value("size", 24), "24 px text; C names can't start with a digit", false),
		px: help(pixels("size"), "Any text size, in pixels", false),
		left: help(value("align", "left"), "Text at the left of its box", false),
		center: help(value("align", "center"), "Text in the middle of its box", false),
		right: help(value("align", "right"), "Text at the right of its box", false),
		...roles("color", "Text colour"),
	},
	text_color: help({ args: 1, color: true, make: (c) => [{ k: "color", v: c }] }, "Text colour from a variable", false),
	primary: help(colour("primary"), "Primary action; buttons only"),
	secondary: help(colour("secondary"), "Secondary action; buttons only", false),
	accent: help(colour("accent"), "Accent action; buttons only", false),
	info: help(colour("info"), "Info action; buttons only", false),
	success: help(colour("success"), "Success action; buttons only", false),
	warning: help(colour("warning"), "Warning action; buttons only", false),
	error: help(colour("error"), "Error action; buttons only"),
	outline: help(value("variant", "outline"), "A line in the colour, filled on hover"),
	ghost: help(value("variant", "ghost"), "Just text until hovered"),
	sm: help(value("control", 0), "Small control, 24 px high", false),
	lg: help(value("control", 2), "Large control, 40 px high", false),
	disabled: help({ args: 1, make: (on) => [{ k: "disabled", v: on ? 1 : 0 }] }, "Mute a button when the condition is true", false),
	rounded: {
		none: help(value("rounded", 0), "Square corners", false),
		sm: help(value("rounded", 4), "4 px corner radius", false),
		md: help(value("rounded", 6), "6 px corner radius", false),
		lg: help(value("rounded", 8), "8 px corner radius"),
		xl: help(value("rounded", 12), "12 px corner radius", false),
		full: help(value("rounded", 9999), "Pill shape"),
		px: help(pixels("rounded"), "Any corner radius, in pixels", false),
	},
	font: {
		bold: help(value("bold"), "Bold text, like font-bold"),
	},
	overflow_y_auto: help(value("overflow_y_auto"), "Scroll a column that's too tall", false),
	scroll_into_view: help({ args: 1, make: (on) => [{ k: "scroll_into_view", v: on ? 1 : 0 }] }, "Scroll the list to this item when the condition turns true", false),
	truncate: help(value("truncate"), "End with an ellipsis when it doesn't fit; labels only", false),
	autofocus: help(value("autofocus"), "Focus this input first", false),
	cache: help({ args: 1, make: () => [{ k: "cache", v: 0 }] }, "Repaint only when the version changes", false),
	p_px: help(pixels("p"), "Padding in pixels", false),
	px_px: help(pixels("px"), "Left and right padding in pixels", false),
	py_px: help(pixels("py"), "Top and bottom padding in pixels", false),
	gap_px: help(pixels("gap"), "Gap in pixels", false),
	w_px: help(pixels("w"), "Width in pixels", false),
	h_px: help(pixels("h"), "Height in pixels", false),
};

// Names from earlier drafts, which didn't mean what Tailwind's do.
const RENAMED = {
	size: "in sw_s.text: sw_s.text.xl, or sw_s.text.px(n)",
	center: "sw_s.items.center",
	bold: "sw_s.font.bold",
	color: "in sw_s.text: sw_s.text.muted, or sw_s.text_color(role)",
	align: "in sw_s.text: sw_s.text.left, .center or .right",
	text_2xl: "sw_s.text._2xl",
	...Object.fromEntries(["xs", "sm", "base", "lg", "xl", "px", "left", "center", "right"].map((n) => [`text_${n}`, `sw_s.text.${n}`])),
};

const RENAMED_CALLS = {
	sw_row: "sw_div(ui, sw_s.flex_row, ...) { }",
	sw_col: "sw_div(ui, ...) { }, which stacks by default",
	sw_row_end: "sw_div_end(ui)",
	sw_col_end: "sw_div_end(ui)",
};
const TINY = { width: 256, height: 180 }; // 256 is Tailwind's 3xs container
const BREAKPOINTS = { sw_xs: 480, sw_sm: 640, sw_md: 768, sw_lg: 1024 };

// min and max count the arguments after ui, except for the names in NO_UI.
const CALLS = {
	sw_div: { sig: "sw_div(ui, ...) { }", insert: "sw_div(ui) {\n}", min: 0, styles: 0, block: "div", text: "A container; stacks its children unless a style says otherwise", guide: false },
	sw_spacer: { sig: "sw_spacer(ui)", min: 0, max: 0, text: "Take up free space", guide: true },
	sw_label: { sig: "sw_label(ui, str, ...)", min: 1, styles: 1, text: "Place text in layout", guide: true },
	sw_btn: { sig: "sw_btn(ui, str, ...)", min: 1, styles: 1, text: "A button; true on activation", guide: true },
	sw_input: { sig: "sw_input(ui, buf, cap, ...)", min: 2, styles: 2, text: "Edit up to cap bytes, including the NUL; true on change", guide: true },
	sw_input_submitted: { sig: "sw_input_submitted(ui)", min: 0, max: 0, text: "Did Enter land in the last input?", guide: false },
	sw_key: { sig: "sw_key(ui, id) { }", insert: "sw_key(ui, i) {\n}", min: 1, max: 1, block: "key", text: "Scope repeated widgets", guide: true },
	sw_space: { sig: "sw_space(ui, w, h)", min: 2, max: 2, text: "Reserve a rectangle and draw in it", guide: true },
	sw_fill: { sig: "sw_fill(ui, rect, r, role)", min: 3, max: 3, text: "Fill with corner radius r", guide: true },
	sw_text: { sig: "sw_text(ui, x, y, str, role)", min: 4, max: 4, text: "Draw text at coordinates", guide: true },
	sw_clip: { sig: "sw_clip(ui, rect) { }", insert: "sw_clip(ui, r) {\n}", min: 1, max: 2, block: "clip", text: "Limit drawing to a region; a third argument rounds it", guide: true },
	sw_text_width: { sig: "sw_text_width(ui, str)", min: 1, max: 1, text: "Width of drawn text", guide: false },
	sw_text_height: { sig: "sw_text_height(ui)", min: 0, max: 0, text: "Height of drawn text", guide: false },
	sw_tiny: { sig: "sw_tiny(ui)", min: 0, max: 0, text: "Is the window too small for the normal layout? Under 256 px wide or 180 px tall", guide: false },
	sw_xs: { sig: "sw_xs(ui)", min: 0, max: 0, text: "Is the window at least 480 px wide? Tailwind has no xs", guide: false },
	sw_sm: { sig: "sw_sm(ui)", min: 0, max: 0, text: "Is the window at least 640 px wide?", guide: false },
	sw_md: { sig: "sw_md(ui)", min: 0, max: 0, text: "Is the window at least 768 px wide?", guide: false },
	sw_lg: { sig: "sw_lg(ui)", min: 0, max: 0, text: "Is the window at least 1024 px wide?", guide: false },
	sw_window_rect: { sig: "sw_window_rect(ui)", min: 0, max: 0, text: "The window, in pixels", guide: false },
	sw_set_theme: { sig: "sw_set_theme(ui, name)", min: 1, max: 1, text: "Switch theme by name", guide: false },
	sw_next_theme: { sig: "sw_next_theme(ui)", min: 0, max: 0, text: "Switch to the next theme", guide: false },
	sw_prev_theme: { sig: "sw_prev_theme(ui)", min: 0, max: 0, text: "Switch to the previous theme", guide: false },
	sw_theme_name: { sig: "sw_theme_name(ui)", min: 0, max: 0, text: "The current theme's name", guide: false },
	sw_theme_at: { sig: "sw_theme_at(i)", min: 1, max: 1, noUi: true, text: "A theme's name by index, or NULL", guide: false },
	sw_div_end: { sig: "sw_div_end(ui)", min: 0, max: 0, text: "Close a sw_div before leaving it early", guide: false },
	sw_key_end: { sig: "sw_key_end(ui)", min: 0, max: 0, text: "Close a key scope before leaving it early", guide: false },
	sw_clip_end: { sig: "sw_clip_end(ui)", min: 0, max: 0, text: "Close a clip before leaving it early", guide: false },
	sw_run: { sig: "sw_run(&app)", min: 1, max: 1, noUi: true, text: "Open the window", guide: false },
};

// Longer notes at the top of the reference.
const GUIDES = [{
	title: "Grids: sw_s.grid_cols(n)",
	intro: "Puts children in n equal columns. They fill the first row from left to right, then start the next one.",
	code: `sw_div(ui, sw_s.grid_cols(3)) {
    sw_btn(ui, "1");
    sw_btn(ui, "2");
    sw_btn(ui, "3");
    sw_btn(ui, "4");
}`,
	points: [
		"The columns are always equal, so children don't need sw_s.flex_1 or sw_s.grow(1).",
		"Swan adds rows as you add children. You only choose the columns.",
		"Each child fills its cell, and a row is as tall as its tallest child.",
		"The gap goes between columns and between rows: 8 px unless you set sw_s.gap(n).",
		"A last row that isn't full leaves its empty cells at the end.",
		"n can be any whole number from 1, including one your code works out from the window's width.",
		"Use sw_s.flex_row instead for a single row, or when children should have different widths. It never wraps.",
		"In Tailwind: grid grid-cols-3 gap-2.",
	],
}];

// The closest name, for "did you mean".
function nearest(name, names) {
	const distance = (a, b) => {
		let row = Array.from({ length: b.length + 1 }, (_, i) => i);
		for (let i = 1; i <= a.length; i++) {
			const next = [i];
			for (let j = 1; j <= b.length; j++)
				next[j] = Math.min(next[j - 1] + 1, row[j] + 1, row[j - 1] + (a[i - 1] !== b[j - 1]));
			row = next;
		}
		return row[b.length];
	};
	const [best] = names.map((n) => [distance(name, n), n]).sort((a, b) => a[0] - b[0]);
	return best && best[0] <= Math.max(2, name.length / 3) ? best[1] : null;
}
const didYouMean = (name, names, prefix = "") => {
	const n = nearest(name, names);
	return n ? `; did you mean ${prefix}${n}?` : "";
};
// The same for a style that's inside a group, such as sw_s.blod.
const inGroup = (name) => Object.entries(STYLES).filter(([, s]) => !s.make)
	.map(([group, s]) => didYouMean(name, Object.keys(s), `sw_s.${group}.`)).find(Boolean) || "";
