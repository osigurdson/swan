// Swan's frame in JavaScript: a port of src/layout.c, and of the styles,
// widget sizes, input and painting in src/ui.c. Function names follow the C.
class SwanError extends Error {
	constructor(message, line) {
		super(message);
		this.line = line;
	}
}

const NONE = -1;
const COL = 0, ROW = 1;
const AUTO = 0, FIXED = 1, FULL = 2;
const START = 0, CENTER = 1, END = 2, BETWEEN = 3, STRETCH = 4;
const LEFT = 0, TOP = 1, RIGHT = 2, BOTTOM = 3;
const SCROLL_GUTTER = 12, ROOT_PADDING = 8, DEFAULT_GAP = 8, TEXT_PX = 14, MAX_DEPTH = 64;
const f32 = Math.fround;
const clamp0 = (v) => (v < 0 ? 0 : v);

// ---- layout.c ----

function layoutDefault() {
	return {
		scroll: null, parent: NONE, first: NONE, last: NONE, next: NONE,
		container: false, dir: COL, wMode: AUTO, hMode: AUTO, justify: START,
		items: START, basisZero: false, shrinks: false, w: 0, h: 0, pad: [0, 0, 0, 0], gap: 0,
		grow: 0, grid: 0, naturalW: 0, naturalH: 0, minW: 0, minH: 0, x: 0, y: 0, width: 0, height: 0,
	};
}

function layoutAppend(nodes, parent, child) {
	const p = nodes[parent];
	nodes[child].parent = parent;
	if (p.last === NONE) p.first = child;
	else nodes[p.last].next = child;
	p.last = child;
}

const childrenOf = (nodes, n) => {
	const out = [];
	for (let c = n.first; c !== NONE; c = nodes[c].next) out.push(nodes[c]);
	return out;
};
// The tallest child in each row of a grid.
const gridRows = (kids, cols) => {
	const rows = [];
	kids.forEach((k, i) => { rows[Math.floor(i / cols)] = Math.max(rows[Math.floor(i / cols)] || 0, k.naturalH); });
	return rows;
};
const total = (sizes, gap) => sizes.reduce((a, b) => a + b, 0) + gap * Math.max(0, sizes.length - 1);

// Grids follow CSS: n equal columns, each row
// as tall as its tallest child, and spare height shared between the rows.
function arrangeGrid(nodes, n) {
	const kids = childrenOf(nodes, n), rows = gridRows(kids, n.grid);
	const ch = clamp0(n.height - n.pad[TOP] - n.pad[BOTTOM]);
	let cw = clamp0(n.width - n.pad[LEFT] - n.pad[RIGHT]), top = n.y + n.pad[TOP];
	const free = ch - total(rows, n.gap);
	if (n.scroll) {
		n.scroll.max = clamp0(-free);
		n.scroll.offset = Math.min(n.scroll.offset, n.scroll.max);
		top -= n.scroll.offset;
		if (n.scroll.max > 0) cw = clamp0(cw - SCROLL_GUTTER);
	}
	const w = clamp0((cw - n.gap * (n.grid - 1)) / n.grid);
	rows.forEach((natural, r) => {
		const h = natural + clamp0(free) / rows.length;
		kids.slice(r * n.grid, (r + 1) * n.grid).forEach((k, c) => {
			k.width = k.wMode === FIXED ? k.w : w;
			k.height = k.hMode === FULL || (k.hMode === AUTO && n.items === STRETCH) ? h : k.naturalH;
			k.x = n.x + n.pad[LEFT] + c * (w + n.gap);
			k.y = top + (n.items === CENTER ? (h - k.height) / 2 : n.items === END ? h - k.height : 0);
		});
		top += h + n.gap;
	});
}

// The least a row or column can be: the minimum of each child that arranging
// can make smaller, and the natural size of the rest.
function measureMin(nodes, n) {
	const row = n.dir === ROW, kids = childrenOf(nodes, n);
	let main = n.gap * Math.max(0, kids.length - 1), cross = 0;
	for (const k of kids) {
		const mode = row ? k.wMode : k.hMode, crossMode = row ? k.hMode : k.wMode;
		const squeezed = k.basisZero || mode === FULL || givesWay(k, row);
		const fills = crossMode === FULL || (crossMode === AUTO && n.items === STRETCH) || (!row && givesWay(k, true));
		main += row ? (squeezed ? k.minW : k.naturalW) : squeezed ? k.minH : k.naturalH;
		cross = Math.max(cross, row ? (fills ? k.minH : k.naturalH) : fills ? k.minW : k.naturalW);
	}
	n.minW = (row ? main : cross) + n.pad[LEFT] + n.pad[RIGHT];
	n.minH = (row ? cross : main) + n.pad[TOP] + n.pad[BOTTOM];
}

function layoutMeasure(nodes) {
	for (let i = nodes.length - 1; i >= 0; i--) {
		const n = nodes[i];
		if (n.grid) {
			const kids = childrenOf(nodes, n);
			n.naturalW = n.grid * Math.max(0, ...kids.map((k) => k.naturalW)) + n.gap * (n.grid - 1) + n.pad[LEFT] + n.pad[RIGHT];
			n.naturalH = total(gridRows(kids, n.grid), n.gap) + n.pad[TOP] + n.pad[BOTTOM];
			n.minW = n.gap * (n.grid - 1) + n.pad[LEFT] + n.pad[RIGHT];
			n.minH = n.naturalH;
		} else if (n.container) {
			const row = n.dir === ROW;
			let main = 0, cross = 0, kids = 0;
			for (let c = n.first; c !== NONE; c = nodes[c].next) {
				main += row ? nodes[c].naturalW : nodes[c].naturalH;
				cross = Math.max(cross, row ? nodes[c].naturalH : nodes[c].naturalW);
				kids++;
			}
			if (kids > 1) main += n.gap * (kids - 1);
			n.naturalW = (row ? main : cross) + n.pad[LEFT] + n.pad[RIGHT];
			n.naturalH = (row ? cross : main) + n.pad[TOP] + n.pad[BOTTOM];
			measureMin(nodes, n);
		}
		if (n.scroll) n.minW = n.minH = 0;
		if (n.scroll && n.hMode === FIXED && n.naturalH > n.h) n.naturalW += SCROLL_GUTTER;
		if (n.wMode === FIXED) { n.naturalW = n.w; n.minW = Math.min(n.minW, n.w); }
		if (n.hMode === FIXED) { n.naturalH = n.h; n.minH = Math.min(n.minH, n.h); }
	}
}

// Does k give up size along its parent's direction when short of room?
const givesWay = (k, row) => (row ? k.shrinks && k.wMode === AUTO : !!k.scroll && k.hMode === AUTO);

function shrinkChildren(nodes, n, row, missing) {
	const kids = childrenOf(nodes, n).filter((k) => givesWay(k, row)), side = row ? "width" : "height";
	const sum = kids.reduce((t, k) => t + k[side], 0);
	if (sum <= 0) return 0;
	const taken = Math.min(missing, sum);
	for (const k of kids) k[side] -= (taken * k[side]) / sum;
	return taken;
}

// Share out the free space among the children that grow. As in CSS, one that
// grows from 0 is never smaller than its contents. Returns the space left.
function growChildren(nodes, n, row, free, growTotal) {
	const kids = childrenOf(nodes, n), side = row ? "width" : "height", least = row ? "minW" : "minH";
	const open = (k) => k.basisZero && k[side] <= 0;
	for (let settled = true; settled; ) {
		const share = free > 0 && growTotal > 0 ? free / growTotal : 0;
		settled = false;
		for (const k of kids)
			if (open(k) && k[least] > share * k.grow) {
				k[side] = k[least];
				free -= k[least];
				growTotal -= k.grow;
				settled = true;
			}
	}
	if (free <= 0 || growTotal <= 0) return free;
	for (const k of kids) if (!k.basisZero || open(k)) k[side] += (free * k.grow) / growTotal;
	return 0;
}

function arrangeChildren(nodes, i) {
	const n = nodes[i], row = n.dir === ROW;
	const cx = n.x + n.pad[LEFT];
	let cy = n.y + n.pad[TOP];
	const cw = clamp0(n.width - n.pad[LEFT] - n.pad[RIGHT]);
	const ch = clamp0(n.height - n.pad[TOP] - n.pad[BOTTOM]);
	const contentMain = row ? cw : ch;
	let contentCross = row ? ch : cw;
	let used = 0, growTotal = 0, kids = 0;

	for (let c = n.first; c !== NONE; c = nodes[c].next) {
		const k = nodes[c];
		const mode = row ? k.wMode : k.hMode;
		const main = k.basisZero ? 0 : mode === FULL ? contentMain : row ? k.naturalW : k.naturalH;
		if (row) k.width = main;
		else k.height = main;
		used += main;
		growTotal += k.grow;
		kids++;
	}
	let free = contentMain - used - (kids ? n.gap * (kids - 1) : 0);
	if (growTotal > 0) free = growChildren(nodes, n, row, free, growTotal);
	if (n.scroll) {
		n.scroll.max = clamp0(-free);
		n.scroll.offset = Math.min(n.scroll.offset, n.scroll.max);
		cy -= n.scroll.offset;
		if (n.scroll.max > 0) contentCross = clamp0(cw - SCROLL_GUTTER);
	} else if (free < 0) free += shrinkChildren(nodes, n, row, -free);
	if (!kids) return;

	let offset = 0, spacing = n.gap;
	if (free > 0) {
		if (n.justify === CENTER) offset = free / 2;
		else if (n.justify === END) offset = free;
		else if (n.justify === BETWEEN && kids > 1) spacing += free / (kids - 1);
	}

	let pos = (row ? cx : cy) + offset;
	for (let c = n.first; c !== NONE; c = nodes[c].next) {
		const k = nodes[c];
		const main = row ? k.width : k.height;
		const crossMode = row ? k.hMode : k.wMode;
		const fill = crossMode === FULL || (crossMode === AUTO && n.items === STRETCH);
		let cross = fill ? contentCross : row ? k.naturalH : k.naturalW;
		if (!row && givesWay(k, true)) cross = Math.min(cross, contentCross);
		const along = n.items === CENTER ? (contentCross - cross) / 2 :
			n.items === END ? contentCross - cross : 0;
		if (row) {
			k.height = cross;
			k.x = pos;
			k.y = cy + along;
		} else {
			k.width = cross;
			k.y = pos;
			k.x = cx + along;
		}
		pos += main + spacing;
	}
}

// A leaf's natural size, which is also its least: its text needs it.
const setNatural = (l, w, h) => { l.naturalW = l.minW = w; l.naturalH = l.minH = h; };

function layoutArrange(nodes, x, y, w, h) {
	if (!nodes.length) return;
	Object.assign(nodes[0], { x, y, width: clamp0(w), height: clamp0(h) });
	for (let i = 0; i < nodes.length; i++)
		if (nodes[i].grid) arrangeGrid(nodes, nodes[i]);
		else if (nodes[i].container) arrangeChildren(nodes, i);
}

// ---- colours ----

function mix(a, b, t) {
	let out = 0;
	for (let shift = 0; shift < 32; shift += 8) {
		const ca = (a >>> shift) & 255, cb = (b >>> shift) & 255;
		out += ((ca * (256 - t) + cb * t) >> 8) * 2 ** shift;
	}
	return out;
}
const withAlpha = (argb, alpha) => (argb & 0xffffff) + alpha * 2 ** 24;
const css = (argb) =>
	`rgba(${(argb >>> 16) & 255},${(argb >>> 8) & 255},${argb & 255},${((argb / 2 ** 24) & 255) / 255})`;
const role = (name) => ROLES.indexOf(name);

function contentOf(c) {
	const name = ROLES[c];
	if (/^base_[123]00$|^muted$/.test(name)) return role("base_content");
	if (name === "base_content") return role("base_100");
	return c % 2 === 0 ? c + 1 : c - 1;
}

const SIZES = [
	{ height: 24, padding: 8, text: 12, min: 40 },
	{ height: 32, padding: 12, text: 14, min: 64 },
	{ height: 40, padding: 16, text: 16, min: 80 },
];

const iround = (v) => (v >= 0 ? Math.floor(v + 0.5) : -Math.floor(-v + 0.5));
const chars = (s) => Array.from(s);
const utf8 = new TextEncoder();
const byteLength = (s) => utf8.encode(s).length;

// ---- ui.c ----

class UI {
	constructor() {
		this.scale = 1;
		this.width = this.height = 0;
		this.theme = THEMES[0];
		this.reset();
	}

	// Forget everything a new program shouldn't inherit.
	reset() {
		this.views = new Map();
		this.pressed = this.released = this.focus = null;
		this.editor = { id: null, cursor: 0, anchor: 0, scroll: 0 };
		this.events = [];
		this.pointer = null;
		this.drag = null;
		this.autofocus = 0;
		this.hits = [];
		this.nextTheme = null;
		this.nodes = [];
		this.layout = [];
	}

	// The font: every glyph is 600/1000 wide, 1020 up and 300 down.
	metrics(px) {
		const s = f32(px * this.scale) / 1000;
		return {
			advance: Math.max(1, Math.trunc(f32(600 * s) + 0.5)),
			ascender: Math.ceil(f32(1020 * s)),
			descender: Math.floor(f32(-300 * s)),
		};
	}
	textWidth(text, px, bold) {
		return (chars(text).length * this.metrics(px).advance + (bold ? 1 : 0)) / this.scale;
	}
	textHeight(px) {
		const m = this.metrics(px);
		return (m.ascender - m.descender) / this.scale;
	}
	color(c, line) {
		if (!Number.isInteger(c) || c < 0 || c >= ROLES.length)
			throw new SwanError(`${c} isn't a theme colour; use sw_c.primary, sw_c.base_200 and so on`, line);
		return this.theme.colors[c];
	}

	addNode(kind, line) {
		const id = this.nodes.length, top = this.stack[this.stack.length - 1];
		const parent = id ? this.nodes[top.node] : null;
		const content = parent ? parent.content : this.theme.colors[role("base_content")];
		const surface = parent ? parent.surface : this.theme.colors[role("base_100")];
		this.layout.push(layoutDefault());
		this.nodes.push({
			kind, line, view: 0, size: 1, textPx: TEXT_PX, textPxSet: false, align: null, variant: null,
			bold: false, disabled: false, bg: null, bgContent: null, text: null, radius: -1, label: null,
			content, parentContent: content, surface, parentSurface: surface, overflow: false, id: null,
		});
		if (id) {
			layoutAppend(this.layout, top.node, id);
			this.nodes[id].view = this.layout[top.node].scroll ? top.node : parent.view;
		}
		this.paint.push({ type: "node", node: id });
		this.drawNode = -1;
		return id;
	}

	applyStyles(id, styles, call, line) {
		const l = this.layout[id], n = this.nodes[id];
		for (const { k, v, name } of styles) {
			if (typeof v === "number" && !(Number.isFinite(v) && v >= 0) && k !== "disabled")
				throw new SwanError(`${call}: ${k} is ${v}; pass a number, 0 or more`, line);
			switch (k) {
			case "dir": case "grid":
				if (!l.container) throw new SwanError(`${call}: sw_s.${k === "grid" ? "grid_cols" : v === ROW ? "flex_row" : "flex_col"} needs a sw_div`, line);
				if (k === "grid" && (!Number.isInteger(v) || v < 1)) throw new SwanError(`${call}: sw_s.grid_cols takes a whole number, 1 or more`, line);
				l.grid = k === "grid" ? v : 0;
				if (k === "dir") l.dir = v;
				break;
			case "w": l.wMode = FIXED; l.w = v; break;
			case "h": l.hMode = FIXED; l.h = v; break;
			case "w_full": l.wMode = FULL; break;
			case "h_full": l.hMode = FULL; break;
			case "p": l.pad = [v, v, v, v]; break;
			case "px": l.pad[LEFT] = l.pad[RIGHT] = v; break;
			case "py": l.pad[TOP] = l.pad[BOTTOM] = v; break;
			case "gap": l.gap = v; break;
			case "grow": l.grow = v; l.basisZero = false; break;
			case "flex_1": l.grow = 1; l.basisZero = true; break;
			case "justify": l.justify = v; break;
			case "items": l.items = v; break;
			case "intent":
				if (n.kind !== "button")
					throw new SwanError(`${call}: sw_s.${name} is for buttons; here, use sw_s.bg.${name} or sw_s.text.${name}`, line);
				// fall through
			case "bg":
				n.bg = this.color(v, line);
				n.bgContent = this.theme.colors[contentOf(v)];
				break;
			case "color": n.text = this.color(v, line); break;
			case "rounded": n.radius = v; break;
			case "bold": n.bold = true; break;
			case "size": n.textPx = Math.trunc(v) & 255; n.textPxSet = true; break;
			case "control": n.size = v; break;
			case "variant": n.variant = v; break;
			case "align": n.align = v; break;
			case "disabled": n.disabled = n.kind === "button" && !!v; break;
			case "truncate":
				if (n.kind !== "label") throw new SwanError(`${call}: sw_s.truncate is for labels; put it on the sw_label with the long text`, line);
				l.shrinks = true;
				break;
			case "autofocus":
				if (n.kind !== "input") throw new SwanError(`${call}: sw_s.autofocus needs a sw_input`, line);
				if (this.autofocus === 0) this.autofocus = id;
				break;
			case "overflow_y_auto":
				if (!l.container) throw new SwanError(`${call}: sw_s.overflow_y_auto needs a sw_div`, line);
				n.overflow = true;
				break;
			case "scroll_into_view": { // every item takes a turn, true or not
				const item = this.identity("", "current");
				if (v && n.view) Object.assign(this.layout[n.view].scroll, { current: id, currentId: item });
				break;
			}
			case "cache": // only changes how often Swan repaints
				if (!l.container) throw new SwanError(`${call}: sw_s.cache needs a sw_div`, line);
				break;
			}
		}
		if (n.overflow && l.dir === ROW && !l.grid)
			throw new SwanError(`${call}: sw_s.overflow_y_auto needs children that stack, so it can't go with sw_s.flex_row`, line);
		if (n.bg !== null) n.surface = n.bg;
		n.content = n.text !== null ? n.text : n.bg !== null ? n.bgContent : n.parentContent;
	}

	// Identity: the call's line, its kind and its turn there, within its scope.
	identity(line, kind) {
		const base = `${this.stack[this.stack.length - 1].scope}/${kind}@${line}`;
		const turn = this.sites.get(base) || 0;
		this.sites.set(base, turn + 1);
		return `${base}#${turn}`;
	}

	begin(kind, styles, line) {
		const call = `sw_${kind}`;
		if (this.stack.length >= MAX_DEPTH)
			throw new SwanError(`${call}: more than ${MAX_DEPTH} containers inside each other`, line);
		const id = this.addNode(kind, line), l = this.layout[id];
		l.container = true;
		l.gap = DEFAULT_GAP;
		l.items = STRETCH;
		this.applyStyles(id, styles, call, line);
		const scope = this.identity(line, kind);
		if (this.nodes[id].overflow) {
			l.scroll = this.views.get(scope) || { offset: 0, max: 0 };
			this.nextViews.set(scope, l.scroll);
			l.scroll.id = scope;
			l.scroll.current = 0;
			l.scroll.currentId = null;
		}
		this.stack.push({ node: id, scope, kind, line });
	}

	beginKey(key, line) {
		const top = this.stack[this.stack.length - 1];
		const scope = `${top.scope}/key:${key}`;
		if (this.sites.has(scope)) throw new SwanError(`sw_key: ${key} is used twice under the same parent`, line);
		this.sites.set(scope, 1);
		this.stack.push({ node: top.node, scope, kind: "key", line });
	}

	end(kind, line) {
		const open = this.stack[this.stack.length - 1];
		if (this.stack.length <= 1)
			throw new SwanError(`sw_${kind}_end: no ${kind} is open`, line);
		if (open.kind !== kind)
			throw new SwanError(`sw_${kind}_end: the open block is a sw_${open.kind} from line ${open.line}; call sw_${open.kind}_end`, line);
		this.stack.pop();
		this.drawNode = -1;
	}

	spacer(line) {
		this.layout[this.addNode("spacer", line)].grow = 1;
	}

	label(text, styles, line) {
		const id = this.addNode("label", line), n = this.nodes[id], l = this.layout[id];
		this.applyStyles(id, styles, "sw_label", line);
		n.label = text;
		setNatural(l, this.textWidth(text, n.textPx, n.bold) + l.pad[LEFT] + l.pad[RIGHT],
			this.textHeight(n.textPx) + l.pad[TOP] + l.pad[BOTTOM]);
		if (l.shrinks) l.minW = l.pad[LEFT] + l.pad[RIGHT];
	}

	button(text, styles, line) {
		const id = this.addNode("button", line), n = this.nodes[id], l = this.layout[id];
		this.applyStyles(id, styles, "sw_btn", line);
		const size = SIZES[n.size];
		if (!n.textPxSet) n.textPx = size.text;
		n.label = text;
		setNatural(l, Math.max(size.min, this.textWidth(text, n.textPx, n.bold) + 2 * size.padding), size.height);
		n.id = this.identity(line, "button");
		if (!n.disabled && this.released === n.id) {
			this.released = null;
			this.acted = true;
			return true;
		}
		return false;
	}

	// buffer is { get(), set(text) }; returns true when the text changed.
	input(buffer, capacity, styles, line) {
		const id = this.addNode("input", line), n = this.nodes[id], l = this.layout[id];
		this.applyStyles(id, styles, "sw_input", line);
		const size = SIZES[n.size];
		if (!n.textPxSet) n.textPx = size.text;
		setNatural(l, 180, size.height);
		l.minW = 0; // long text scrolls inside it
		n.id = this.identity(line, "input");
		const changed = this.editBuffer(n.id, buffer, capacity);
		n.label = buffer.get();
		return changed;
	}

	space(w, h, line) {
		if (w < 0 || h < 0) throw new SwanError(`sw_space: size ${w} x ${h} is negative; pass 0 or more`, line);
		const id = this.addNode("space", line);
		Object.assign(this.layout[id], { naturalW: w, naturalH: h, wMode: FIXED, hMode: FIXED, w, h });
		this.drawNode = id;
	}
	target() {
		return this.drawNode >= 0 ? this.drawNode : this.stack[this.stack.length - 1].node;
	}
	fill(r, radius, argb, line) {
		if (radius < 0) throw new SwanError(`sw_fill: radius is ${radius}; pass 0 for square corners`, line);
		this.paint.push({ type: "fill", node: this.target(), r, radius, argb });
	}
	text(x, y, text, argb) {
		this.paint.push({ type: "text", node: this.target(), r: { x, y, w: 0, h: 0 }, text, argb });
	}
	clipBegin(r, radius, line) {
		if (this.clipLine) throw new SwanError(`sw_clip: clips don't nest; the one from line ${this.clipLine} is still open`, line);
		this.clipLine = line;
		this.paint.push({ type: "clip", node: this.target(), r, radius });
	}
	clipEnd(line) {
		if (!this.clipLine) throw new SwanError("sw_clip_end: no clip is open", line);
		this.clipLine = 0;
		this.paint.push({ type: "unclip" });
	}

	setTheme(name) {
		const theme = THEMES.find((t) => t.name === name);
		if (theme && theme !== this.theme) {
			this.nextTheme = theme;
			this.acted = true;
		}
		return !!theme;
	}

	// ---- edit.c, with character rather than byte offsets ----

	editBuffer(id, buffer, capacity) {
		const e = this.previousEditor.id === id ? { ...this.previousEditor } :
			{ id, cursor: 0, anchor: 0, scroll: 0 };
		let text = chars(buffer.get()), changed = false;
		e.cursor = Math.min(e.cursor, text.length);
		e.anchor = Math.min(e.anchor, text.length);
		this.submitted = false;
		for (const ev of this.events) {
			if (ev.target !== id) continue;
			let pos = e.cursor, lo = Math.min(pos, e.anchor), hi = Math.max(pos, e.anchor);
			let insert = null;
			switch (ev.op) {
			case "submit": this.submitted = true; continue;
			case "all": e.anchor = 0; e.cursor = text.length; continue;
			case "point": pos = Math.min(ev.column, text.length); break;
			case "home": pos = 0; break;
			case "end": pos = text.length; break;
			case "left": pos = !ev.shift && lo !== hi ? lo : Math.max(0, pos - 1); break;
			case "right": pos = !ev.shift && lo !== hi ? hi : Math.min(text.length, pos + 1); break;
			case "insert": insert = chars(ev.text); break;
			case "backspace": if (lo === hi && lo) lo--; insert = []; break;
			case "delete": if (lo === hi) hi = Math.min(text.length, hi + 1); insert = []; break;
			}
			if (insert) {
				const rest = byteLength(text.slice(0, lo).concat(text.slice(hi)).join(""));
				let fits = 0, bytes = 0;
				while (fits < insert.length && (bytes += byteLength(insert[fits])) <= capacity - 1 - rest) fits++;
				if (insert.length && !fits) continue;
				insert = insert.slice(0, fits);
				changed ||= text.slice(lo, hi).join("") !== insert.join("");
				text.splice(lo, hi - lo, ...insert);
				e.cursor = e.anchor = lo + insert.length;
				continue;
			}
			e.cursor = pos;
			if (!ev.shift) e.anchor = pos;
		}
		if (changed) buffer.set(text.join(""));
		if (this.focus === id) this.editor = e;
		if (changed || this.submitted) this.acted = true;
		return changed;
	}

	// ---- one frame ----

	build(draw) {
		this.nextViews = new Map();
		if (this.nextTheme) this.theme = this.nextTheme;
		this.nextTheme = null;
		const last = { nodes: this.nodes, layout: this.layout, paint: this.paint, views: this.views, editor: this.editor };
		this.nodes = [];
		this.layout = [];
		this.paint = [];
		this.sites = new Map();
		this.stack = [{ node: 0, scope: "", kind: "window", line: 0 }];
		this.previousEditor = this.editor;
		this.editor = { id: null, cursor: 0, anchor: 0, scroll: 0 };
		this.submitted = this.acted = false;
		this.clipLine = 0;
		this.drawNode = -1;
		try {
			const root = this.layout[this.addNode("window", 0)];
			Object.assign(root, {
				container: true, items: STRETCH, gap: DEFAULT_GAP, w: this.width, h: this.height,
				wMode: this.width ? FIXED : AUTO, hMode: this.height ? FIXED : AUTO,
				pad: [ROOT_PADDING, ROOT_PADDING, ROOT_PADDING, ROOT_PADDING],
			});
			draw(this);
			if (this.clipLine) throw new SwanError("this sw_clip is still open at the end of draw; call sw_clip_end first", this.clipLine);
			if (this.stack.length > 1) {
				const { kind, line } = this.stack[this.stack.length - 1];
				throw new SwanError(`this sw_${kind} is still open at the end of draw: a return or break inside the block skips its close, so call sw_${kind}_end first`, line);
			}
		} catch (e) {
			Object.assign(this, last); // keep showing the last good frame
			this.events = [];
			this.released = null;
			throw e;
		}
		this.views = this.nextViews;
		this.events = [];
		if (this.focus !== this.editor.id) this.focus = null;
		layoutMeasure(this.layout);
	}

	// swan__fit: a dimension of 0 takes the size of the first content.
	fit(draw) {
		if (this.width && this.height) return;
		const scale = this.scale;
		this.scale = 1;
		try {
			this.build(draw);
		} finally {
			this.scale = scale;
		}
		this.autofocus = 0;
		this.fitted = { width: 0, height: 0 };
		for (const [side, natural] of [["width", "naturalW"], ["height", "naturalH"]])
			this[side] ||= this.fitted[side] = Math.ceil(Math.min(this.layout[0][natural], 16384));
	}

	// Too small for the normal layout? A side that was sized to fit the content
	// doesn't count, or a small popup would switch itself to its tiny version.
	tiny() {
		return ["width", "height"].some((side) => this[side] && this[side] < TINY[side] && this[side] !== this.fitted?.[side]);
	}

	frame(draw, ctx) {
		this.build(draw);
		layoutArrange(this.layout, 0, 0, this.width, this.height);
		if (this.autofocus > 0) {
			const n = this.nodes[this.autofocus], end = chars(n.label).length;
			this.focus = n.id;
			this.editor = { id: n.id, cursor: end, anchor: end, scroll: 0 };
			if (n.view) {
				this.reveal(this.autofocus);
				layoutArrange(this.layout, 0, 0, this.width, this.height);
			}
		}
		this.autofocus = -1;
		for (const i of this.scrollNodes()) {
			const scroll = this.layout[i].scroll;
			if (scroll.current && scroll.currentId !== scroll.shownId) {
				this.reveal(scroll.current);
				layoutArrange(this.layout, 0, 0, this.width, this.height);
			}
			scroll.shownId = scroll.currentId;
		}
		this.hits = [];
		this.nodes.forEach((n, node) => {
			if (n.disabled || (n.kind !== "button" && n.kind !== "input")) return;
			const hit = { node, id: n.id };
			if (n.kind === "input") this.inputHit(node, hit);
			this.hits.push(hit);
		});
		if (!this.hits.some((h) => h.id === this.pressed)) this.pressed = null;
		this.released = null;
		if (ctx) this.paintAll(ctx);
		return this.acted;
	}

	// ---- pointer, scrolling and focus ----

	viewWidth(l) {
		return l.scroll.max > 0 ? Math.max(0, l.width - SCROLL_GUTTER) : l.width;
	}
	inViews(id, x, y) {
		for (let v = this.nodes[id].view; v; v = this.nodes[v].view) {
			const l = this.layout[v];
			if (x < l.x || x >= l.x + this.viewWidth(l) || y < l.y || y >= l.y + l.height) return false;
		}
		return true;
	}
	pointsAt(id, p = this.pointer) {
		const l = this.layout[id];
		return !!p && p.x >= l.x && p.x < l.x + l.width && p.y >= l.y && p.y < l.y + l.height && this.inViews(id, p.x, p.y);
	}
	widgetAt(p) {
		return this.hits.find((h) => this.pointsAt(h.node, p));
	}
	scrollNodes() { // innermost first
		return this.layout.map((l, i) => i).filter((i) => this.layout[i].scroll).reverse();
	}
	moveView(scroll, delta) {
		const old = scroll.offset;
		scroll.offset = Math.min(scroll.max, Math.max(0, old + delta));
		return old !== scroll.offset;
	}
	wheel(delta) {
		return this.scrollNodes().some((i) => this.pointsAt(i) && this.moveView(this.layout[i].scroll, delta));
	}
	thumb(l) {
		const h = Math.min(l.height * 0.8, Math.max(16, (l.height * l.height) / (l.height + l.scroll.max)));
		return { h, y: l.y + ((l.height - h) * l.scroll.offset) / l.scroll.max };
	}
	reveal(id) {
		let y = this.layout[id].y;
		const h = this.layout[id].height;
		for (let v = this.nodes[id].view; v; v = this.nodes[v].view) {
			const l = this.layout[v], old = l.scroll.offset;
			if (y < l.y) this.moveView(l.scroll, y - l.y);
			else if (y + h > l.y + l.height) this.moveView(l.scroll, y + h - l.y - l.height);
			y -= l.scroll.offset - old;
		}
	}
	event(op, more) {
		if (this.focus) this.events.push({ op, target: this.focus, ...more });
	}
	point(hit, drag) {
		const col = (this.pointer.x - this.layout[hit.node].x - hit.inset) / hit.advance;
		this.focus = hit.id;
		this.event("point", { column: col < 0 ? 0 : Math.floor(col + 0.5), shift: drag });
	}
	press() {
		for (const i of this.scrollNodes()) {
			const l = this.layout[i];
			if (!(l.scroll.max > 0) || !this.pointsAt(i) || this.pointer.x < l.x + this.viewWidth(l)) continue;
			const t = this.thumb(l), inset = this.pointer.y - t.y;
			if (inset < 0 || inset >= t.h) this.moveView(l.scroll, inset < 0 ? -l.height : l.height);
			else this.drag = { scroll: l.scroll.id, inset };
			return;
		}
		const hit = this.widgetAt(this.pointer);
		this.focus = null;
		if (!hit) return;
		if (hit.advance) {
			this.point(hit, false);
			this.drag = { input: hit.id };
		} else {
			this.pressed = hit.id;
		}
	}
	move() {
		if (!this.drag) return;
		if (this.drag.input) {
			const hit = this.hits.find((h) => h.id === this.drag.input);
			if (hit) this.point(hit, true);
			return;
		}
		const l = this.layout.find((n) => n.scroll && n.scroll.id === this.drag.scroll);
		if (!l) return;
		const travel = l.height - this.thumb(l).h;
		const pos = this.pointer.y - this.drag.inset - l.y;
		if (travel > 0) this.moveView(l.scroll, (pos * l.scroll.max) / travel - l.scroll.offset);
	}
	release() {
		const hit = this.pointer && this.widgetAt(this.pointer);
		this.drag = null;
		if (this.pressed && hit && hit.id === this.pressed) this.released = this.pressed;
		this.pressed = null;
	}
	tab(backwards) {
		const n = this.hits.length;
		let i = this.hits.findIndex((h) => h.id === this.focus);
		if (i < 0) i = backwards ? 0 : n - 1;
		for (let j = 0; j < n; j++) {
			i = (i + (backwards ? n - 1 : 1)) % n;
			if (this.hits[i].advance) {
				this.focus = this.hits[i].id;
				this.reveal(this.hits[i].node);
				this.event("all");
				return;
			}
		}
	}

	// ---- painting, in buffer pixels ----

	toBuffer(x, y, w, h) {
		const s = this.scale, x0 = iround(x * s), y0 = iround(y * s);
		return { x: x0, y: y0, w: iround((x + w) * s) - x0, h: iround((y + h) * s) - y0 };
	}
	rect(id) {
		const l = this.layout[id];
		return this.toBuffer(l.x, l.y, l.width, l.height);
	}
	fillRect(ctx, r, radius, argb) {
		if (r.w <= 0 || r.h <= 0) return;
		ctx.fillStyle = css(argb);
		ctx.beginPath();
		ctx.roundRect(r.x, r.y, r.w, r.h, Math.max(0, Math.min(radius, r.w / 2, r.h / 2)));
		ctx.fill();
	}
	drawText(ctx, x, baseline, text, px, bold, argb) {
		const { advance } = this.metrics(px);
		ctx.font = `${px * this.scale}px "Swan Mono"`;
		ctx.fillStyle = css(argb);
		chars(text).forEach((c, i) => {
			ctx.fillText(c, x + i * advance, baseline);
			if (bold) ctx.fillText(c, x + i * advance + 1, baseline);
		});
	}
	paintText(ctx, x, r, text, px, bold, argb, centre) {
		const m = this.metrics(px);
		const top = centre ? Math.trunc((r.h - (m.ascender - m.descender)) / 2) : 0;
		this.drawText(ctx, x, r.y + top + m.ascender, text, px, bold, argb);
	}
	controlRadius(n) {
		return (n.radius >= 0 ? n.radius : this.theme.radius) * this.scale;
	}

	paintButton(ctx, id) {
		const n = this.nodes[id], r = this.rect(id), radius = this.controlRadius(n);
		const colors = this.theme.colors;
		const hover = !n.disabled && this.pointsAt(id) && (!this.pressed || this.pressed === n.id);
		const down = hover && this.pressed === n.id;
		const border = Math.max(1, iround(this.scale));
		const hasBg = n.bg !== null;
		let face = 0, line = 0, text;
		if (n.variant === "outline") {
			const color = hasBg ? n.bg : n.parentContent, on = hasBg ? n.bgContent : n.parentSurface;
			line = color;
			face = hover ? (down ? mix(color, on, 48) : color) : n.parentSurface;
			text = hover ? on : n.text ?? color;
		} else if (n.variant === "ghost") {
			text = n.text ?? (hasBg ? n.bg : n.parentContent);
			face = hover ? withAlpha(text, down ? 0x3d : 0x1f) : 0;
		} else {
			const bg = hasBg ? n.bg : colors[role("neutral")], on = hasBg ? n.bgContent : colors[role("neutral_content")];
			face = down ? mix(bg, on, 60) : hover ? mix(bg, on, 30) : bg;
			text = n.text ?? on;
			line = hasBg ? 0 : mix(bg, on, 64);
		}
		if (n.disabled) {
			const bg = n.parentSurface, fg = n.parentContent;
			if (!n.variant) face = mix(bg, fg, 28);
			if (line) line = mix(bg, fg, 64);
			text = mix(bg, fg, 156);
		}
		if (line) {
			this.fillRect(ctx, r, radius, line);
			this.fillRect(ctx, { x: r.x + border, y: r.y + border, w: r.w - 2 * border, h: r.h - 2 * border }, radius - border, face);
		} else if (face) {
			this.fillRect(ctx, r, radius, face);
		}
		const width = chars(n.label).length * this.metrics(n.textPx).advance + (n.bold ? 1 : 0);
		const pad = iround(SIZES[n.size].padding * this.scale);
		const x = n.align === "left" ? r.x + pad : n.align === "right" ? r.x + r.w - pad - width :
			r.x + Math.trunc((r.w - width) / 2);
		this.paintText(ctx, x, r, n.label, n.textPx, n.bold, text, true);
	}

	inputHit(id, h) {
		const n = this.nodes[id], { advance } = this.metrics(n.textPx);
		const pad = iround(SIZES[n.size].padding * this.scale);
		let scroll = 0;
		if (this.focus === n.id) {
			const visible = Math.max(0, Math.trunc((this.rect(id).w - 2 * pad - 2) / advance));
			const caret = this.editor.cursor, end = chars(n.label).length;
			scroll = Math.min(this.editor.scroll, end - visible);
			scroll = Math.max(0, Math.min(caret, Math.max(scroll, caret - visible)));
			this.editor.scroll = scroll;
		}
		h.advance = advance / this.scale;
		h.inset = (pad - scroll * advance) / this.scale;
	}

	paintInput(ctx, id) {
		const n = this.nodes[id], r = this.rect(id), colors = this.theme.colors;
		const active = this.focus === n.id, radius = this.controlRadius(n);
		const border = iround(this.scale * (active ? 2 : 1));
		const bg = n.bg ?? colors[role("base_200")];
		const fg = n.text !== null || n.bg !== null ? n.content : colors[role("base_content")];
		this.fillRect(ctx, r, radius, colors[role(active ? "primary" : "base_300")]);
		const inner = { x: r.x + border, y: r.y + border, w: r.w - 2 * border, h: r.h - 2 * border };
		this.fillRect(ctx, inner, radius - border, bg);
		const pad = iround(SIZES[n.size].padding * this.scale), { advance } = this.metrics(n.textPx);
		if (r.w <= 2 * pad || inner.h <= 0) return;
		ctx.save();
		ctx.beginPath();
		ctx.rect(r.x + pad, inner.y, r.w - 2 * pad, inner.h);
		ctx.clip();
		let x = r.x + pad;
		if (active) {
			x -= this.editor.scroll * advance;
			const a = x + this.editor.anchor * advance, b = x + this.editor.cursor * advance;
			if (a !== b)
				this.fillRect(ctx, { x: Math.min(a, b), y: inner.y + 2, w: Math.abs(a - b), h: inner.h - 4 }, 0, mix(bg, colors[role("primary")], 110));
			this.fillRect(ctx, { x: b, y: inner.y + 2, w: iround(this.scale), h: inner.h - 4 }, 0, fg);
		}
		this.paintText(ctx, x, r, n.label, n.textPx, n.bold, fg, true);
		ctx.restore();
	}

	paintNode(ctx, id) {
		const n = this.nodes[id], l = this.layout[id];
		if (n.bg !== null && n.kind !== "button" && n.kind !== "input")
			this.fillRect(ctx, this.rect(id), Math.max(0, n.radius) * this.scale, n.bg);
		if (l.scroll && l.scroll.max > 0 && l.width >= SCROLL_GUTTER) {
			const t = this.thumb(l);
			this.fillRect(ctx, this.toBuffer(l.x + l.width - 8, t.y, 4, t.h), 2 * this.scale, this.theme.colors[role("muted")]);
		}
		if (n.kind === "button") this.paintButton(ctx, id);
		if (n.kind === "input") this.paintInput(ctx, id);
		if (n.kind === "label") {
			const inner = this.toBuffer(l.x + l.pad[LEFT], l.y + l.pad[TOP],
				l.width - l.pad[LEFT] - l.pad[RIGHT], l.height - l.pad[TOP] - l.pad[BOTTOM]);
			const advance = this.metrics(n.textPx).advance, bold = n.bold ? 1 : 0;
			const width = chars(n.label).length * advance + bold;
			if (l.shrinks && width > inner.w + 1) {
				const count = Math.floor((inner.w + 1 - bold) / advance);
				if (count >= 1)
					this.paintText(ctx, inner.x, inner, chars(n.label).slice(0, count - 1).join("") + "\u2026", n.textPx, n.bold, n.content, false);
				return;
			}
			const x = inner.x + (n.align === "right" ? inner.w - width : n.align === "center" ? Math.trunc((inner.w - width) / 2) : 0);
			this.paintText(ctx, x, inner, n.label, n.textPx, n.bold, n.content, false);
		}
	}

	paintAll(ctx) {
		ctx.fillStyle = css(this.theme.colors[role("base_100")]);
		ctx.fillRect(0, 0, ctx.canvas.width, ctx.canvas.height);
		let clip = null;
		for (const p of this.paint) {
			if (p.type === "unclip") {
				clip = null;
				continue;
			}
			const box = this.layout[p.node];
			const at = p.r && this.toBuffer(box.x + p.r.x, box.y + p.r.y, p.r.w, p.r.h);
			if (p.type === "clip") {
				clip = { ...at, radius: Math.min(p.radius * this.scale, at.w / 2, at.h / 2) };
				continue;
			}
			ctx.save();
			for (let v = this.nodes[p.node].view; v; v = this.nodes[v].view) {
				const l = this.layout[v], r = this.toBuffer(l.x, l.y, this.viewWidth(l), l.height);
				ctx.beginPath();
				ctx.rect(r.x, r.y, r.w, r.h);
				ctx.clip();
			}
			if (clip) {
				ctx.beginPath();
				ctx.roundRect(clip.x, clip.y, Math.max(0, clip.w), Math.max(0, clip.h), Math.max(0, clip.radius));
				ctx.clip();
			}
			if (p.type === "node") this.paintNode(ctx, p.node);
			else if (p.type === "fill") this.fillRect(ctx, at, p.radius * this.scale, p.argb);
			else this.drawText(ctx, at.x, at.y + this.metrics(TEXT_PX).ascender, p.text, TEXT_PX, false, p.argb);
			ctx.restore();
		}
	}

	kindOf(id) {
		const l = this.layout[id], { kind } = this.nodes[id];
		return kind !== "div" ? kind : l.grid ? "grid" : l.dir === ROW ? "row" : "col";
	}

	// The tree as SWAN_DEBUG=layout prints it.
	dump() {
		const g = (v) => String(Number(v.toPrecision(6)));
		return this.layout.map((l, i) => {
			let depth = 0;
			for (let p = l.parent; p !== NONE; p = this.layout[p].parent) depth++;
			const n = this.nodes[i];
			const label = n.label === null ? "" : ` "${n.label}"`;
			return { depth, line: n.line, text: `${"  ".repeat(depth)}${this.kindOf(i)}${label} at ${g(l.x)},${g(l.y)} size ${g(l.width)} x ${g(l.height)}` };
		});
	}
}
