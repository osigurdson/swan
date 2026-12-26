// The page: the editor, the preview window and the panels under it.
const $ = (id) => document.getElementById(id);
const canvas = $("canvas"), ctx = canvas.getContext("2d");
const ui = new UI();
let example = EXAMPLES[0], program = null, custom = null, timer = null, errorLine = null, nodeLine = null;

const store = {
	get(key) { try { return localStorage.getItem(`swan-playground:${key}`); } catch { return null; } },
	set(key, value) {
		try {
			if (value === null) localStorage.removeItem(`swan-playground:${key}`);
			else localStorage.setItem(`swan-playground:${key}`, value);
		} catch { /* a private window: drafts just aren't kept */ }
	},
};

// ---- editor ----

const styleNames = (tree, path) => Object.entries(tree).map(([name, s]) => ({
	name, full: `${path}.${name}`, style: s, text: s.make ? s.text : Object.keys(s).join(", "),
}));

function complete(cm) {
	const cursor = cm.getCursor(), before = cm.getLine(cursor.line).slice(0, cursor.ch);
	const m = /\bsw_[\w.]*$/.exec(before) || /\bSW_\w*$/.exec(before);
	if (!m) return null;
	const dot = m[0].lastIndexOf("."), path = m[0].slice(0, Math.max(dot, 0)), typed = m[0].slice(dot + 1);
	let list = [];
	if (path === "sw_c") {
		list = ROLES.map((name) => ({ name, insert: name, text: "" }));
	} else if (path === "sw_s" || path.startsWith("sw_s.")) {
		const at = path.split(".").slice(1).reduce((t, k) => (t && !t.make ? t[k] : null), STYLES);
		if (at && !at.make) list = styleNames(at, path).map(({ name, style, text }) => ({
			name, text, insert: style.args ? `${name}()` : style.make ? name : `${name}.`, back: style.args ? 1 : 0, again: !style.make,
		}));
	} else if (!path) {
		list = [
			{ name: "sw_s", insert: "sw_s.", text: "Styles", again: true },
			{ name: "sw_c", insert: "sw_c.", text: "Theme colours", again: true },
			{ name: "SW_STYLE", insert: "SW_STYLE()", back: 1, text: "Bundle styles into a sw_style" },
			...Object.entries(CALLS).map(([name, c]) => ({ name, text: c.text, insert: c.noUi ? `${name}()` : c.max === 0 ? `${name}(ui)` : `${name}(ui, )`, back: c.max === 0 ? 0 : 1 })),
		];
	}
	const rank = (n) => (n.startsWith(typed) ? 0 : n.includes(typed) ? 1 : 2);
	list = list.filter((c) => rank(c.name) < 2).sort((a, b) => rank(a.name) - rank(b.name));
	if (!list.length || (list.length === 1 && list[0].insert === typed)) return null;
	const from = { line: cursor.line, ch: cursor.ch - typed.length };
	return {
		from, to: cursor,
		list: list.map((c) => ({
			text: c.insert,
			render(el) {
				el.append(c.name);
				if (c.text) el.append(Object.assign(document.createElement("small"), { textContent: c.text }));
			},
			hint(cm) {
				// Vim mode has no auto-closing, so the ) is left to type.
				const open = c.back && $("vim").checked;
				cm.replaceRange(open ? c.insert.slice(0, -1) : c.insert, from, cursor, "+input");
				if (c.back && !open) cm.setCursor({ line: from.line, ch: from.ch + c.insert.length - c.back });
				if (c.again) setTimeout(() => showHints(cm));
			},
		})),
	};
}
function showHints(cm) {
	cm.showHint({
		hint: complete, completeSingle: false,
		extraKeys: {
			// One Esc closes the list and leaves insert mode.
			Esc(cm, list) {
				list.close();
				if ($("vim").checked) CodeMirror.Vim.handleKey(cm, "<Esc>", "user");
			},
		},
	});
}

const COLUMNS = 80;
const editor = CodeMirror($("editor"), {
	mode: "text/x-csrc", theme: "swan", lineNumbers: true, matchBrackets: true, autoCloseBrackets: true,
	rulers: [{ column: COLUMNS }], indentUnit: 4, tabSize: 4, indentWithTabs: false,
	extraKeys: {
		"Ctrl-Space": showHints,
		"Ctrl-C": (cm) => (cm.somethingSelected() ? void copyText(cm.getSelection()) : CodeMirror.Pass),
		Tab: (cm) => (cm.somethingSelected() ? cm.indentSelection("add") : cm.replaceSelection("    ", "end")),
	},
});
editor.addOverlay({
	token(stream) {
		if (stream.match(/^(?:sw_\w+|SW_STYLE)\b/)) return "sw";
		if (!stream.match(/^\w+/)) stream.next();
		return null;
	},
});
// Tint what runs past the ruler.
editor.addOverlay({
	token(stream) {
		const past = () => CodeMirror.countColumn(stream.string, stream.pos, stream.tabSize) >= COLUMNS;
		if (past()) {
			stream.skipToEnd();
			return "over";
		}
		while (!stream.eol() && !past()) stream.next();
		return null;
	},
});
editor.on("cursorActivity", () => {
	const { line, ch } = editor.getCursor(), tab = editor.getOption("tabSize"), text = editor.getLine(line);
	const width = CodeMirror.countColumn(text, text.length, tab);
	$("position").textContent = `col ${CodeMirror.countColumn(text, ch, tab) + 1}   line is ${width} wide`;
	$("position").className = width > COLUMNS ? "over" : "";
});
editor.on("inputRead", (cm, change) => {
	if (/^[\w.]$/.test(change.text[0]) && !cm.state.completionActive) {
		const { line, ch } = cm.getCursor();
		if (/\bsw_[\w.]*$/i.test(cm.getLine(line).slice(0, ch))) showHints(cm);
	}
});

async function copyText(text) {
	try {
		await navigator.clipboard.writeText(text);
		return true;
	} catch { // no permission: copy from a hidden text box instead
		const focused = document.activeElement, box = document.createElement("textarea");
		box.value = text;
		box.style.cssText = "position:fixed;opacity:0";
		document.body.append(box);
		box.select();
		const ok = document.execCommand("copy");
		box.remove();
		focused?.focus();
		return ok;
	}
}
// Vim's yanks and Ctrl+C reach the system clipboard too.
const registers = CodeMirror.Vim.getRegisterController(), pushText = registers.pushText;
registers.pushText = function (name, operator, text, ...rest) {
	if (operator === "yank") copyText(text);
	return pushText.call(this, name, operator, text, ...rest);
};

// In Vim, everything typed in one insert is one undo step.
function endUndoStep() {
	if (editor.state.vim && !editor.state.vim.insertMode) editor.changeGeneration(true);
}
editor.on("vim-mode-change", endUndoStep);
editor.on("vim-command-done", endUndoStep);
function setVim(on) {
	editor.setOption("historyEventDelay", on ? Infinity : 1250);
	editor.setOption("autoCloseBrackets", !on);
	editor.setOption("keyMap", on ? "vim" : "default");
}

function mark(old, line, name) {
	if (old) editor.removeLineClass(old, "background", name);
	return line > 0 && line <= editor.lineCount() ? editor.addLineClass(line - 1, "background", name) : null;
}
function jump(line) {
	if (!(line > 0)) return;
	editor.setCursor({ line: line - 1, ch: editor.getLine(line - 1)?.search(/\S/) ?? 0 });
	editor.scrollIntoView(null, 80);
	editor.focus();
}

// ---- running ----

function report(e) {
	if (e && !(e instanceof SwanError)) {
		console.error(e);
		e = new SwanError(`the playground itself failed: ${e.message}`, 0);
	}
	$("error").hidden = !e;
	if (e) {
		$("error").textContent = `${e.line ? `Line ${e.line}: ` : ""}${e.message}`;
		$("error").onclick = () => jump(e.line);
	}
	errorLine = mark(errorLine, e?.line, "line-error");
}
function log(text) {
	const li = document.createElement("li");
	li.textContent = text;
	$("log").append(li);
	while ($("log").childElementCount > 300) $("log").firstChild.remove();
	$("panel").scrollTop = $("log").hidden ? $("panel").scrollTop : $("panel").scrollHeight;
	if (!$("inspect").checked) $("hint").textContent = text;
}

// Start the program from its first frame. Until the new code works, the
// last program that did stays on screen.
function start() {
	const lines = [], next = new UI();
	try {
		const p = new Program(editor.getValue(), (text) => lines.push(text));
		if (p.app.poll) p.app.poll();
		next.theme = ui.nextTheme || ui.theme;
		if (p.app.theme && p.app.theme !== program?.app.theme) next.theme = THEMES.find((t) => t.name === p.app.theme);
		const size = $("fill").checked ? paneSize() : custom || p.app;
		next.width = size.width;
		next.height = size.height;
		next.fit(p.app.draw);
		next.width = Math.max(16, next.width);
		next.height = Math.max(16, next.height);
		next.frame(p.app.draw, null); // the whole first frame has to work
		program = p;
	} catch (e) {
		report(e);
		return;
	}
	ui.reset();
	Object.assign(ui, { theme: next.theme, width: next.width, height: next.height, fitted: next.fitted });
	program.log = log;
	lines.length = 0;
	clearInterval(timer);
	if (program.app.poll && program.app.pollMs > 0)
		timer = setInterval(() => attempt(() => program.app.poll() && frame()), Math.max(16, program.app.pollMs));
	report(null);
	attempt(frame);
}
function attempt(run) {
	try {
		run();
	} catch (e) {
		report(e);
	}
}

function frame() {
	if (!program) return;
	const zoom = Number($("zoom").value), dpr = window.devicePixelRatio || 1;
	ui.scale = zoom * dpr;
	const w = Math.round(ui.width * ui.scale), h = Math.round(ui.height * ui.scale);
	if (canvas.width !== w || canvas.height !== h) {
		canvas.width = w;
		canvas.height = h;
		canvas.style.width = `${w / dpr}px`;
		canvas.style.height = `${h / dpr}px`;
	}
	// A click can change what's already drawn, so Swan draws again.
	for (let i = 0; i < 8 && ui.frame(program.app.draw, ctx); i++);
	paintPage();
	const at = Object.keys(BREAKPOINTS).filter((b) => ui.width >= BREAKPOINTS[b]).pop();
	$("dimensions").textContent = [`${ui.width} × ${ui.height}`, at?.slice(3), ui.tiny() && "tiny"].filter(Boolean).join("  ");
	$("fit").hidden = !custom;
	if (!$("tree").hidden) showTree();
	inspect();
}
function paintPage() {
	if (paintPage.theme === ui.theme) return;
	paintPage.theme = ui.theme;
	ROLES.forEach((name, i) => document.documentElement.style.setProperty(`--${name}`, `#${(ui.theme.colors[i] & 0xffffff).toString(16).padStart(6, "0")}`));
	$("theme").value = ui.theme.name;
	// Native controls follow the theme's brightness.
	const c = ui.theme.colors[role("base_100")];
	document.documentElement.style.colorScheme = ((c >> 16) & 255) + ((c >> 8) & 255) + (c & 255) > 382 ? "light" : "dark";
}

// ---- input to the app ----

function locate(e) {
	const box = canvas.getBoundingClientRect(), zoom = Number($("zoom").value);
	ui.pointer = { x: (e.clientX - box.left) / zoom, y: (e.clientY - box.top) / zoom };
}
canvas.addEventListener("pointermove", (e) => {
	locate(e);
	ui.move();
	const over = ui.widgetAt(ui.pointer);
	canvas.style.cursor = $("inspect").checked ? "crosshair" : !over ? "default" : over.advance ? "text" : "pointer";
	attempt(frame);
});
canvas.addEventListener("pointerdown", (e) => {
	if (e.button) return;
	locate(e);
	if ($("inspect").checked) {
		const id = nodeUnder();
		if (id > 0) jump(ui.nodes[id].line);
		e.preventDefault();
		return;
	}
	canvas.setPointerCapture(e.pointerId);
	ui.press();
	attempt(frame);
});
canvas.addEventListener("pointerup", (e) => {
	if (e.button || $("inspect").checked) return;
	locate(e);
	ui.release();
	attempt(frame);
});
canvas.addEventListener("pointerleave", () => {
	ui.pointer = null;
	attempt(frame);
});
canvas.addEventListener("wheel", (e) => {
	locate(e);
	if (ui.wheel(e.deltaMode ? e.deltaY * 30 : e.deltaY)) {
		e.preventDefault();
		attempt(frame);
	}
}, { passive: false });
const selection = () => {
	const n = ui.nodes.find((n) => n.id && n.id === ui.focus);
	const { cursor, anchor } = ui.editor;
	return n ? chars(n.label).slice(Math.min(cursor, anchor), Math.max(cursor, anchor)).join("") : "";
};
canvas.addEventListener("keydown", (e) => {
	const ctrl = e.ctrlKey || e.metaKey, shift = e.shiftKey;
	if (e.key === "Tab") {
		// Leave the canvas when there's no input to move to.
		if (!ui.hits.some((h) => h.advance)) return;
		ui.tab(shift);
	} else if (!ui.focus) {
		return;
	} else if (e.key === "Escape") {
		ui.focus = null;
	} else if (ctrl) {
		if (e.key.toLowerCase() !== "a") return;
		ui.event("all");
	} else {
		const op = { ArrowLeft: "left", ArrowRight: "right", Home: "home", End: "end", Backspace: "backspace", Delete: "delete", Enter: "submit" }[e.key];
		if (op) ui.event(op, { shift });
		else if (chars(e.key).length === 1 && !e.altKey) ui.event("insert", { text: e.key });
		else return;
	}
	e.preventDefault();
	attempt(frame);
});
for (const type of ["copy", "cut", "paste"])
	document.addEventListener(type, (e) => {
		if (document.activeElement !== canvas || !ui.focus) return;
		e.preventDefault();
		if (type === "paste") ui.event("insert", { text: e.clipboardData.getData("text/plain").replace(/[\r\n]+/g, " ") });
		else {
			if (!selection()) return;
			e.clipboardData.setData("text/plain", selection());
			if (type === "cut") ui.event("delete");
		}
		attempt(frame);
	});

// ---- resizing ----

// The window that fills the pane, inside the stage's 24 px of padding.
function paneSize() {
	const zoom = Number($("zoom").value), stage = $("stage");
	const size = (pane) => Math.max(40, Math.floor((pane - 48) / zoom));
	return { width: size(stage.clientWidth), height: size(stage.clientHeight) };
}
function setFill(on) {
	$("fill").checked = on;
	$("stage").classList.toggle("fill", on);
	store.set(`fill:${example.name}`, on === !!example.fill ? null : on ? "on" : "off");
}
function refill() {
	if ($("fill").checked) Object.assign(ui, paneSize());
	attempt(frame);
}
function undoResize() {
	custom = null;
	if (!program) return;
	Object.assign(ui, { width: program.app.width, height: program.app.height });
	attempt(() => {
		ui.fit(program.app.draw);
		frame();
	});
}
$("fill").onchange = () => {
	setFill($("fill").checked);
	undoResize();
	refill();
};
new ResizeObserver(refill).observe($("stage"));

// Collapsed, the panel leaves only its tabs.
function setPanel(open) {
	$("panel").hidden = !open;
	$("collapse").textContent = open ? "Hide" : "Show";
	$("collapse").setAttribute("aria-expanded", open);
	store.set("panel", open ? null : "hidden");
}
$("collapse").onclick = () => setPanel($("panel").hidden);
setPanel(store.get("panel") !== "hidden");

// The dividers beside the editor and above the panel.
document.querySelectorAll(".split").forEach((split) => {
	const root = document.documentElement.style, across = split.classList.contains("x");
	const name = across ? "--source" : "--panel", saved = store.get(name);
	if (saved) root.setProperty(name, saved);
	split.addEventListener("pointerdown", (e) => {
		e.preventDefault();
		split.setPointerCapture(e.pointerId);
		split.classList.add("held");
		const box = (across ? document.querySelector("main") : $("result")).getBoundingClientRect();
		const start = across ? $("source").offsetWidth - e.clientX : $("panel").offsetHeight + e.clientY;
		split.onpointermove = (e) => {
			const share = across ? (start + e.clientX) / box.width : (start - e.clientY) / box.height;
			// Dragged nearly shut, the panel collapses.
			if (!across) setPanel(share > .05);
			if (!across && share <= .05) return;
			const value = `${(Math.max(.05, Math.min(across ? .92 : .85, share)) * 100).toFixed(2)}%`;
			root.setProperty(name, value);
			store.set(name, value);
			if (across) editor.refresh();
		};
		split.onpointerup = split.onpointercancel = () => {
			split.onpointermove = null;
			split.classList.remove("held");
		};
	});
	split.ondblclick = () => {
		root.removeProperty(name);
		store.set(name, null);
		editor.refresh();
	};
});

document.querySelectorAll(".grip").forEach((grip) => {
	grip.addEventListener("pointerdown", (e) => {
		e.preventDefault();
		grip.setPointerCapture(e.pointerId);
		setFill(false); // dragging the window itself sets its size
		const from = { x: e.clientX, y: e.clientY, width: ui.width, height: ui.height }, zoom = Number($("zoom").value);
		// The window is centred, so its edge moves half as fast as its size.
		const free = $("stage").clientWidth - 48 > ui.width * zoom ? 2 : 1, freeY = $("stage").clientHeight - 48 > ui.height * zoom ? 2 : 1;
		grip.onpointermove = (e) => {
			const size = (start, delta) => Math.max(40, Math.min(2000, Math.round(start + delta / zoom)));
			if (grip.dataset.x) ui.width = size(from.width, (e.clientX - from.x) * free);
			if (grip.dataset.y) ui.height = size(from.height, (e.clientY - from.y) * freeY);
			custom = { width: ui.width, height: ui.height };
			attempt(frame);
		};
		grip.onpointerup = grip.onpointercancel = () => { grip.onpointermove = null; };
	});
});
$("fit").onclick = undoResize;

// ---- inspecting ----

function nodeUnder() {
	for (let i = ui.nodes.length - 1; i >= 0; i--)
		if (ui.pointsAt(i)) return i;
	return -1;
}
function inspect(id = $("inspect").checked ? nodeUnder() : -1) {
	const on = id >= 0, n = ui.nodes[id], l = ui.layout[id], zoom = Number($("zoom").value);
	$("outline").hidden = !on;
	nodeLine = mark(nodeLine, on ? n.line : 0, "line-node");
	if (!on) return;
	const place = (el, x, y, w, h) => Object.assign(el.style, { left: `${x * zoom}px`, top: `${y * zoom}px`, width: `${Math.max(0, w) * zoom}px`, height: `${Math.max(0, h) * zoom}px` });
	place($("outline"), l.x, l.y, l.width, l.height);
	place($("inner"), l.pad[LEFT], l.pad[TOP], l.width - l.pad[LEFT] - l.pad[RIGHT], l.height - l.pad[TOP] - l.pad[BOTTOM]);
	const r = (v) => Math.round(v * 100) / 100;
	const [left, top, right, bottom] = l.pad;
	const parts = [`${ui.kindOf(id)}  ${r(l.width)} × ${r(l.height)} at ${r(l.x)}, ${r(l.y)}`];
	if (left || top || right || bottom) parts.push(`padding ${left === top && top === right && right === bottom ? left : `${top} ${right} ${bottom} ${left}`}`);
	if (l.container) parts.push(`gap ${l.gap}`);
	if (l.grow) parts.push(l.basisZero ? "flex_1" : `grow ${l.grow}`);
	$("hint").textContent = parts.join("   ");
}
function showTree() {
	$("tree").replaceChildren(...ui.dump().map(({ text, line }, id) => {
		const li = document.createElement("li");
		li.textContent = text;
		li.onmouseenter = () => inspect(id);
		li.onclick = () => jump(line);
		return li;
	}));
}
$("tree").onmouseleave = () => inspect();
$("inspect").onchange = () => {
	$("hint").textContent = $("inspect").checked ? "Point at a box. Click it to go to its line." : "";
	inspect();
};

// ---- reference ----

function insert(text) {
	if ($("vim").checked && !editor.state.vim?.insertMode) CodeMirror.Vim.handleKey(editor, "i", "user");
	editor.replaceSelection(text, "end");
	editor.focus();
}
function reference() {
	const section = (title, items) => {
		const h2 = Object.assign(document.createElement("h2"), { textContent: title });
		const names = Object.assign(document.createElement("div"), { className: "names" });
		for (const { label, text, code, guide = true, colour } of items) {
			const b = document.createElement("button"), c = document.createElement("code"), s = document.createElement("span");
			if (colour) {
				const swatch = Object.assign(document.createElement("i"), { className: "swatch" });
				swatch.style.background = `var(--${colour})`;
				c.append(swatch);
			}
			c.append(label);
			s.textContent = text;
			b.append(c, s);
			b.className = guide ? "" : "new";
			b.title = `Insert ${code}`;
			b.onclick = () => insert(code);
			names.append(b);
		}
		return [h2, names];
	};
	const styles = (tree, path) => Object.entries(tree).flatMap(([name, s]) => s.make ?
		[{ label: `${path}.${name}${s.args ? "(n)".replace("n", s.color ? "role" : "n") : ""}`, code: `${path}.${name}${s.args ? (s.color ? "(sw_c.primary)" : "(2)") : ""}`, text: s.text, guide: s.guide }] :
		styles(Object.fromEntries(Object.entries(s).filter(([, v]) => !v.role)), `${path}.${name}`));
	const p = document.createElement("p");
	p.append("Click a name to insert it. ", Object.assign(document.createElement("span"), { textContent: "*", style: "color:var(--warning)" }), " marks names the field guide doesn't have: they follow Tailwind, or carry over what Swan can do today.");
	const guides = GUIDES.map((g) => {
		const el = (tag, props, ...kids) => {
			const e = Object.assign(document.createElement(tag), props);
			e.append(...kids);
			return e;
		};
		return el("details", {}, el("summary", {}, g.title), el("p", {}, g.intro), el("pre", {}, g.code),
			el("ul", {}, ...g.points.map((text) => el("li", {}, text))));
	});
	$("reference").replaceChildren(p, ...guides,
		...section("Calls", Object.entries(CALLS).map(([name, c]) => ({ label: c.sig, code: c.insert || c.sig.replace(/, \.\.\./, ""), text: c.text, guide: c.guide }))),
		...section("Styles", [{ label: "SW_STYLE(...)", code: "const sw_style card = SW_STYLE(sw_s.p(4));", text: "Bundle styles; later ones win" },
			{ label: "sw_s.bg.primary", code: "sw_s.bg.primary", text: "Background, with matching text; any theme colour" },
			{ label: "sw_s.text.muted", code: "sw_s.text.muted", text: "Text colour; any theme colour" }, ...styles(STYLES, "sw_s")]),
		...section("Theme colours, after sw_s.bg. or sw_s.text., or sw_c. when drawing", ROLES.map((name) => ({ label: name, code: name, text: "", colour: name }))));
}

// ---- controls ----

function tab(name) {
	document.querySelectorAll("nav [data-tab]").forEach((b) => b.setAttribute("aria-selected", b.dataset.tab === name));
	for (const id of ["reference", "tree", "log"]) $(id).hidden = id !== name;
	if (name === "tree") showTree();
}
document.querySelectorAll("nav [data-tab]").forEach((b) => { b.onclick = () => {
	setPanel(true);
	tab(b.dataset.tab);
}; });

function open(next, code = store.get(`draft:${next.name}`) ?? next.code) {
	example = next;
	custom = null;
	setFill((store.get(`fill:${next.name}`) ?? (next.fill ? "on" : "off")) === "on");
	store.set("example", next.name);
	$("example").value = next.name;
	$("note").firstElementChild.textContent = next.note;
	$("hint").textContent = "";
	$("log").replaceChildren();
	open.quiet = true;
	editor.setValue(code);
	editor.clearHistory();
	open.quiet = false;
	start();
}
let pending;
editor.on("change", () => {
	if (open.quiet) return;
	const code = editor.getValue();
	store.set(`draft:${example.name}`, code === example.code ? null : code);
	clearTimeout(pending);
	pending = setTimeout(start, 120);
});

$("example").append(...EXAMPLES.map((e) => new Option(e.name)));
$("theme").append(...THEMES.map((t) => new Option(t.name)));
$("example").onchange = () => open(EXAMPLES.find((e) => e.name === $("example").value));
$("theme").onchange = () => {
	ui.theme = THEMES.find((t) => t.name === $("theme").value);
	attempt(frame);
};
$("zoom").onchange = refill;
$("vim").onchange = () => {
	store.set("vim", $("vim").checked ? "on" : "off");
	setVim($("vim").checked);
	editor.focus();
};
$("reset").onclick = () => {
	store.set(`draft:${example.name}`, null);
	open(example, example.code);
};
$("copy").onclick = async () => {
	$("copy").textContent = (await copyText(editor.getValue())) ? "Copied" : "Copy failed";
	setTimeout(() => { $("copy").textContent = "Copy code"; }, 1500);
};
window.addEventListener("resize", () => attempt(frame));

reference();
tab("reference");
$("vim").checked = store.get("vim") !== "off";
setVim($("vim").checked);
paintPage();
document.fonts.load('14px "Swan Mono"').finally(() => open(EXAMPLES.find((e) => e.name === store.get("example")) || EXAMPLES[0]));
