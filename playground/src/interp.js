// A small C interpreter: enough of the language to run a Swan app's state,
// draw and poll. It walks the syntax tree and calls the UI class.
//
// Values: ints are JS numbers, floats are Flt, string literals are JS
// strings, NULL is 0. Every variable, field and array element is a cell
// { v, t }, and a pointer is a Ptr into a list of cells.
class Flt {
	constructor(v) { this.v = v; }
}
class Ptr {
	constructor(cells, i = 0) { this.cells = cells; this.i = i; }
}
class Arr {
	constructor(cells, t) { this.cells = cells; this.t = t; }
}
class Struct {
	constructor(t, f) { this.t = t; this.f = f; }
}
class Style {
	constructor(props) { this.props = props; }
}
class Fn {
	constructor(def) { this.def = def; }
}

const T = {
	int: { k: "int", size: 4 }, char: { k: "char", size: 1 }, bool: { k: "bool", size: 1 },
	float: { k: "float", size: 4 }, double: { k: "float", size: 8 }, void: { k: "void", size: 1 },
	style: { k: "style", size: 16 }, ui: { k: "ui", size: 8 },
};
const ptrTo = (to) => ({ k: "ptr", to, size: 8 });
const structOf = (name, fields) => ({ k: "struct", name, fields });
const RECT = structOf("swan_rect", ["x", "y", "w", "h"].map((name) => ({ name, t: T.int })));
const INT_NAMES = "size_t ssize_t int8_t int16_t int32_t int64_t uint8_t uint16_t uint32_t uint64_t time_t".split(" ");
const BASIC = "void char short int long float double signed unsigned bool _Bool".split(" ");
const QUALIFIERS = "const static volatile extern inline register restrict".split(" ");

function lex(source) {
	const out = [], defines = new Map();
	let i = 0, line = 1;
	const re = /(\s+|\/\/[^\n]*|\/\*[\s\S]*?\*\/)|(#(?:[^\n\\]|\\[\s\S])*)|([A-Za-z_]\w*)|(0[xX][\da-fA-F]+[uUlL]*|(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?[fFuUlL]*)|"((?:[^"\\\n]|\\.)*)"|'((?:[^'\\\n]|\\.)+)'|(\.\.\.|<<=|>>=|->|\+\+|--|&&|\|\||[-+*\/%&|^=!<>]=|<<|>>|[-+*\/%&|^~!=<>?:;,.(){}\[\]])/y;
	while (i < source.length) {
		re.lastIndex = i;
		const m = re.exec(source);
		if (!m) {
			const c = source[i];
			throw new SwanError(c === '"' ? "this string has no closing quote" : source.startsWith("/*", i) ? "this comment has no closing */" : `unexpected character ${c}`, line);
		}
		const at = { line, start: i };
		if (m[2]) {
			const d = /^#\s*define\s+([A-Za-z_]\w*)(\(?)([\s\S]*)$/.exec(m[2]);
			if (d && d[2]) throw new SwanError("the playground only supports #define NAME value, without parameters", line);
			if (d) defines.set(d[1], lex(d[3].replace(/\\\n/g, " ")).slice(0, -1));
			else if (!/^#\s*include\b/.test(m[2])) throw new SwanError("the playground only supports #include and #define", line);
		} else if (m[3]) {
			if (defines.has(m[3])) out.push(...defines.get(m[3]).map((t) => ({ ...t, ...at })));
			else out.push({ t: "id", v: m[3], ...at });
		} else if (m[4]) {
			const hex = /^0x/i.test(m[4]);
			const float = !hex && /[.eEfF]/.test(m[4]);
			const n = hex ? parseInt(m[4], 16) : parseFloat(m[4]);
			out.push({ t: "num", v: float ? new Flt(n) : n, ...at });
		} else if (m[5] !== undefined) {
			const last = out[out.length - 1], v = unescape_(m[5]);
			if (last && last.t === "str") last.v += v;
			else out.push({ t: "str", v, ...at });
		} else if (m[6]) {
			out.push({ t: "num", v: unescape_(m[6]).codePointAt(0), ...at });
		} else if (m[7]) {
			out.push({ t: "p", v: m[7], ...at });
		}
		line += (m[0].match(/\n/g) || []).length;
		i += m[0].length;
	}
	out.push({ t: "eof", v: "the end of the code", line, start: i });
	return out;
}

function unescape_(s) {
	const simple = { n: "\n", t: "\t", r: "\r", 0: "\0", a: "\x07", b: "\b", f: "\f", v: "\v" };
	const bytes = [];
	const flush = () => bytes.length ? new TextDecoder().decode(new Uint8Array(bytes.splice(0))) : "";
	let out = "";
	for (const [all, u, U, x, c] of s.matchAll(/\\u([\da-fA-F]{4})|\\U([\da-fA-F]{8})|\\x([\da-fA-F]{1,2})|\\(.)|[^\\]/gsu)) {
		if (x) {
			bytes.push(parseInt(x, 16));
			continue;
		}
		out += flush();
		out += u || U ? String.fromCodePoint(parseInt(u || U, 16)) : c ? simple[c] ?? c : all;
	}
	return out + flush();
}

const BINARY = [["||"], ["&&"], ["|"], ["^"], ["&"], ["==", "!="], ["<", ">", "<=", ">="], ["<<", ">>"], ["+", "-"], ["*", "/", "%"]];
const ASSIGN = ["=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>="];

class Parser {
	constructor(source) {
		this.toks = lex(source);
		this.i = 0;
		const theme = structOf("swan_theme", [{ name: "name", t: ptrTo(T.char) }, { name: "colors", t: { k: "arr", of: T.int, n: ROLES.length } }, { name: "radius", t: T.int }]);
		const app = structOf("swan_app", [
			{ name: "name", t: ptrTo(T.char) }, { name: "width", t: T.int }, { name: "height", t: T.int },
			{ name: "state", t: ptrTo(T.void) }, { name: "draw", t: ptrTo(T.void) }, { name: "poll", t: ptrTo(T.void) },
			{ name: "poll_ms", t: T.int }, { name: "theme", t: ptrTo(T.char) }, { name: "custom_theme", t: ptrTo(theme) },
		]);
		this.structs = new Map([["swan_ui", T.ui], ["sw_ui", T.ui], ["swan_app", app], ["sw_app", app], ["swan_rect", RECT], ["sw_rect", RECT], ["swan_theme", theme]]);
		this.types = new Map([["sw_style", T.style], ["sw_color", T.int], ["sw_rect", RECT], ["sw_ui", T.ui], ["sw_app", app], ...INT_NAMES.map((n) => [n, { k: "int", size: /64|size|time/.test(n) ? 8 : 4 }])]);
		this.enums = [];
		this.styleUses = [];
	}
	get tok() { return this.toks[this.i]; }
	is(v) { return (this.tok.t === "p" || this.tok.t === "id") && this.tok.v === v; }
	take(v) { return this.is(v) ? this.toks[this.i++] : null; }
	fail(message, tok = this.tok) { throw new SwanError(message, tok.line); }
	need(v, why = "") {
		if (this.is(v)) return this.toks[this.i++];
		const last = this.toks[this.i - 1];
		// A missing ; belongs to the line it's missing from.
		this.fail(`expected ${v}${why || (last ? ` after ${last.t === "str" ? "the string" : last.v instanceof Flt ? last.v.v : last.v}` : "")}, found ${this.tok.t === "str" ? "a string" : this.tok.v instanceof Flt ? this.tok.v.v : this.tok.v}`, v === ";" || v === ")" ? last || this.tok : this.tok);
	}
	name(what) {
		if (this.tok.t !== "id") this.fail(`expected ${what}, found ${this.tok.v}`);
		return this.toks[this.i++].v;
	}

	program() {
		// Without a function in the code, it's the body of draw.
		const bare = !this.toks.some((t, i) => t.t === "p" && t.v === "{" && this.toks[i - 1]?.v === ")" && this.isFunction(i - 1));
		const body = [];
		while (this.tok.t !== "eof") {
			if (bare) body.push(this.statement());
			else if (this.is(";")) this.i++;
			else if (!this.isType()) this.fail(this.tok.v === "}" ? "this } has no matching {" : `statements belong inside a function; found ${this.tok.v}`);
			else body.push(this.declaration(true));
		}
		return { bare, body, enums: this.enums };
	}
	isFunction(close) { // the ")" at close ends "type name(...)"
		let depth = 0, j = close;
		for (; j >= 0; j--) {
			if (this.toks[j].v === ")" && this.toks[j].t === "p") depth++;
			if (this.toks[j].v === "(" && this.toks[j].t === "p" && --depth === 0) break;
		}
		const name = this.toks[j - 1], type = this.toks[j - 2];
		return name?.t === "id" && !["if", "for", "while", "switch"].includes(name.v) &&
			(type?.v === "*" || (type?.t === "id" && !["return", "else", "do"].includes(type.v)));
	}

	isType(i = this.i) {
		const t = this.toks[i];
		return t.t === "id" && (BASIC.includes(t.v) || QUALIFIERS.includes(t.v) || ["struct", "enum", "typedef", "union"].includes(t.v) || this.types.has(t.v));
	}
	specifiers() {
		let type = null, isStatic = false;
		const words = [];
		for (;;) {
			const tok = this.tok;
			if (tok.t !== "id") break;
			if (QUALIFIERS.includes(tok.v)) {
				isStatic ||= tok.v === "static";
				this.i++;
			} else if (tok.v === "union") {
				this.fail("the playground doesn't support unions");
			} else if (tok.v === "struct" && !type) {
				type = this.struct();
			} else if (tok.v === "enum" && !type) {
				type = this.enum();
			} else if (BASIC.includes(tok.v)) {
				words.push(tok.v);
				this.i++;
			} else if (!type && !words.length && this.types.has(tok.v)) {
				type = this.types.get(tok.v);
				this.i++;
			} else {
				break;
			}
		}
		if (!type) {
			if (!words.length) this.fail(`expected a type, found ${this.tok.v}`);
			type = words.includes("void") ? T.void : words.includes("float") ? T.float : words.includes("double") ? T.double :
				words.includes("char") ? T.char : /bool/i.test(words.join()) ? T.bool : words.includes("long") ? { k: "int", size: 8 } : T.int;
		}
		return { type, isStatic };
	}
	struct() {
		this.need("struct");
		const line = this.tok.line, name = this.tok.t === "id" ? this.name() : null;
		let type = name && this.structs.get(name);
		if (!type) {
			type = structOf(name, null);
			if (name) this.structs.set(name, type);
		}
		if (this.take("{")) {
			if (type.fields) throw new SwanError(`struct ${name} is already defined`, line);
			const fields = [];
			while (!this.take("}")) {
				const { type: base } = this.specifiers();
				do {
					const d = this.declarator(base);
					fields.push({ name: d.name, t: d.type });
				} while (this.take(","));
				this.need(";");
			}
			type.fields = fields;
		}
		return type;
	}
	enum() {
		this.need("enum");
		if (this.tok.t === "id") this.i++;
		if (this.take("{")) {
			while (!this.take("}")) {
				const line = this.tok.line;
				this.enums.push({ name: this.name("a name"), value: this.take("=") ? this.ternary() : null, line });
				if (!this.is("}")) this.need(",");
			}
		}
		return T.int;
	}
	declarator(type, abstract = false) {
		while (this.take("*")) {
			type = ptrTo(type);
			while (QUALIFIERS.includes(this.tok.v)) this.i++;
		}
		let name = null;
		if (this.is("(") && this.toks[this.i + 1].v === "*") { // a function pointer
			this.i += 2;
			name = this.name("a name");
			this.need(")");
			this.need("(");
			for (let depth = 1; depth;) {
				if (this.tok.t === "eof") this.fail("expected )");
				depth += this.is("(") ? 1 : this.is(")") ? -1 : 0;
				this.i++;
			}
			return { name, type: ptrTo(T.void) };
		}
		if (!abstract || (this.tok.t === "id" && !this.isType())) name = this.name("a name");
		const sizes = [];
		while (this.take("[")) {
			sizes.push(this.is("]") ? null : this.expr());
			this.need("]");
		}
		for (const n of sizes.reverse()) type = { k: "arr", of: type, n };
		return { name, type };
	}
	declaration(top) {
		const line = this.tok.line;
		const typedef = this.take("typedef");
		const { type: base, isStatic } = this.specifiers();
		const items = [];
		if (this.take(";")) return { k: "decl", items, line };
		do {
			const at = this.tok.line, d = this.declarator(base);
			if (typedef) {
				this.types.set(d.name, d.type);
				continue;
			}
			if (this.is("(")) {
				if (!top) this.fail("functions can't be defined inside a function");
				return this.func(d, at);
			}
			if (d.type.k === "void") this.fail(`${d.name} can't have type void`);
			items.push({ name: d.name, type: d.type, isStatic: isStatic || top, init: this.take("=") ? this.initializer() : null, line: at });
		} while (this.take(","));
		this.need(";");
		return { k: "decl", items, line };
	}
	func(d, line) {
		this.need("(");
		const params = [];
		if (!this.take(")")) {
			do {
				if (this.is("void") && this.toks[this.i + 1].v === ")") {
					this.i++;
					break;
				}
				const { type } = this.specifiers();
				const p = this.declarator(type, true);
				if (p.type.k === "arr") p.type = ptrTo(p.type.of);
				params.push(p);
			} while (this.take(","));
			this.need(")");
		}
		if (this.take(";")) return { k: "proto", name: d.name, line };
		if (!this.is("{")) this.fail("expected { to start the function");
		return { k: "func", name: d.name, type: d.type, params, body: this.block(), line };
	}
	initializer() {
		if (!this.is("{")) return this.assignment();
		const line = this.need("{").line, items = [];
		while (!this.take("}")) {
			const path = [];
			while (this.is(".") || this.is("[")) {
				if (this.take(".")) path.push({ field: this.name("a field") });
				else {
					this.need("[");
					path.push({ index: this.expr() });
					this.need("]");
				}
			}
			if (path.length) this.need("=");
			items.push({ path, value: this.initializer() });
			if (!this.is("}")) this.need(",");
		}
		return { k: "list", items, line };
	}

	block() {
		const open = this.need("{"), body = [];
		while (!this.take("}")) {
			if (this.tok.t === "eof") throw new SwanError("this { is never closed", open.line);
			body.push(this.statement());
		}
		return { k: "block", body, line: open.line };
	}
	statement() {
		const tok = this.tok, line = tok.line;
		if (this.is("{")) return this.block();
		if (this.take(";")) return { k: "block", body: [], line };
		if (tok.t === "p" && tok.v === "}") this.fail("this } has no matching {");
		if (tok.t === "id") {
			switch (tok.v) {
			case "if": {
				this.i++;
				const cond = this.parens(), then = this.statement();
				return { k: "if", cond, then, other: this.take("else") ? this.statement() : null, line };
			}
			case "while": this.i++; return { k: "for", cond: this.parens(), body: this.statement(), line };
			case "do": {
				this.i++;
				const body = this.statement();
				this.need("while");
				const cond = this.parens();
				this.need(";");
				return { k: "do", cond, body, line };
			}
			case "for": {
				this.i++;
				this.need("(");
				let init = null;
				if (this.isType()) init = this.declaration(false);
				else if (!this.take(";")) {
					init = { k: "expr", e: this.expr(), line };
					this.need(";");
				}
				const cond = this.is(";") ? null : this.expr();
				this.need(";");
				const step = this.is(")") ? null : this.expr();
				this.need(")");
				return { k: "for", init, cond, step, body: this.statement(), line };
			}
			case "switch": {
				this.i++;
				const value = this.parens(), body = [];
				this.need("{");
				while (!this.take("}")) {
					if (this.take("case")) {
						body.push({ k: "case", value: this.ternary() });
						this.need(":");
					} else if (this.is("default") && this.toks[this.i + 1].v === ":") {
						this.i += 2;
						body.push({ k: "case", value: null });
					} else {
						body.push(this.statement());
					}
				}
				return { k: "switch", value, body, line };
			}
			case "return": {
				this.i++;
				const value = this.is(";") ? null : this.expr();
				this.need(";");
				return { k: "return", value, line };
			}
			case "break": case "continue":
				this.i++;
				this.need(";");
				return { k: tok.v, line };
			case "goto": this.fail("the playground doesn't support goto");
			case "else": this.fail("this else has no matching if");
			}
			const call = CALLS[tok.v];
			if (call?.block) {
				this.i++;
				const args = this.args(tok);
				if (this.is(";") && call.block !== "key") this.fail(`${tok.v} opens a block; follow it with { }, not ;`, tok);
				return { k: "scope", kind: call.block, args, body: this.statement(), line };
			}
			if (this.isType()) return this.declaration(false);
		}
		const e = this.expr();
		this.need(";");
		return { k: "expr", e, line };
	}
	parens() {
		this.need("(");
		const e = this.expr();
		this.need(")");
		return e;
	}

	// The arguments of a call named by tok, checked against the API table.
	args(tok) {
		this.need("(");
		const args = [];
		if (!this.take(")")) {
			do {
				if (this.is(")")) this.fail("expected an argument after the comma");
				args.push(this.assignment());
			} while (this.take(","));
			this.need(")");
		}
		const call = CALLS[tok.v];
		if (call) {
			const first = args[0], given = args.length - (call.noUi ? 0 : 1);
			const isStyle = first && (first.k === "style" || first.k === "role" || (first.k === "num" && first.v !== 0) || first.k === "str");
			if (!call.noUi && (!first || isStyle)) throw new SwanError(`${tok.v} needs ui as its first argument: ${call.sig}`, tok.line);
			if (given < call.min || given > (call.max ?? Infinity))
				throw new SwanError(`too ${given < call.min ? "few" : "many"} arguments: ${call.sig}`, tok.line);
		}
		return args;
	}

	expr() {
		let e = this.assignment();
		while (this.is(",")) {
			const line = this.need(",").line;
			e = { k: "comma", a: e, b: this.assignment(), line };
		}
		return e;
	}
	assignment() {
		const left = this.ternary(), tok = this.tok;
		if (tok.t === "p" && ASSIGN.includes(tok.v)) {
			this.i++;
			return { k: "assign", op: tok.v.slice(0, -1), left, right: this.assignment(), line: tok.line };
		}
		return left;
	}
	ternary() {
		const cond = this.binary(0), tok = this.tok;
		if (!this.take("?")) return cond;
		const a = this.expr();
		this.need(":");
		return { k: "cond", cond, a, b: this.ternary(), line: tok.line };
	}
	binary(level) {
		if (level === BINARY.length) return this.unary();
		let a = this.binary(level + 1);
		while (this.tok.t === "p" && BINARY[level].includes(this.tok.v)) {
			const { v: op, line } = this.toks[this.i++];
			a = { k: "bin", op, a, b: this.binary(level + 1), line };
		}
		return a;
	}
	unary() {
		const { v, t, line } = this.tok;
		if (t === "p" && ["-", "+", "!", "~", "*", "&", "++", "--"].includes(v)) {
			this.i++;
			return { k: v === "++" || v === "--" ? "pre" : "un", op: v, e: this.unary(), line };
		}
		if (t === "id" && v === "sizeof") {
			this.i++;
			if (this.is("(") && this.isType(this.i + 1)) {
				this.i++;
				const type = this.typeName();
				return { k: "sizeof", type, line };
			}
			return { k: "sizeof", e: this.unary(), line };
		}
		if (t === "p" && v === "(" && this.isType(this.i + 1)) {
			this.i++;
			const type = this.typeName();
			if (this.is("{")) return this.postfix({ k: "literal", type, init: this.initializer(), line });
			return { k: "cast", type, e: this.unary(), line };
		}
		return this.postfix(this.primary());
	}
	typeName() {
		const { type } = this.specifiers(), d = this.declarator(type, true);
		this.need(")");
		return d.type;
	}
	primary() {
		const tok = this.tok, { line } = tok;
		if (tok.t === "num") return this.i++, { k: "num", v: tok.v, line };
		if (tok.t === "str") return this.i++, { k: "str", v: tok.v, line };
		if (this.is("(")) return this.parens();
		if (tok.t !== "id") this.fail(`expected a value, found ${tok.v}`);
		this.i++;
		if (tok.v === "sw_s") return this.style(tok);
		if (tok.v === "sw_c") {
			this.need(".");
			const name = this.name("a theme colour");
			if (!ROLES.includes(name)) this.fail(`sw_c has no ${name}${didYouMean(name, ROLES, "sw_c.")}`, tok);
			return { k: "role", v: ROLES.indexOf(name), line };
		}
		if (tok.v === "SW_STYLE") {
			const args = this.args(tok);
			return { k: "bundle", args, line };
		}
		const moved = RENAMED_CALLS[tok.v.replace(/^swan_/, "sw_")];
		if (moved) this.fail(`${tok.v} is now ${moved}`, tok);
		if (/^(SWAN_|swan_)/.test(tok.v) && tok.v !== "swan_run") {
			const now = { swan_button: "sw_btn", swan_clip_begin: "sw_clip" }[tok.v] || tok.v.replace(/^swan_/, "sw_");
			this.fail(CALLS[now] ? `${tok.v} is the old name; use ${CALLS[now].sig}` : tok.v.startsWith("SWAN_") ? `${tok.v} is the old style; use sw_s. for styles and sw_c. for colours` : `${tok.v} isn't in the playground, which covers the core API`, tok);
		}
		if (tok.v.startsWith("sw_cmp_")) this.fail(`${tok.v} is a component; the playground covers the core API only`, tok);
		if (tok.v.startsWith("sw_") && !CALLS[tok.v] && this.is("(")) this.fail(`there is no ${tok.v}${didYouMean(tok.v, Object.keys(CALLS))}`, tok);
		if (CALLS[tok.v]?.block) this.fail(`${tok.v} opens a block, so it can't be used as a value`, tok);
		return { k: "id", v: tok.v, line, tok };
	}
	style(tok) {
		let at = STYLES, path = "sw_s";
		do {
			this.need(".");
			const name = this.name("a style");
			if (at === STYLES && RENAMED[name]) this.fail(`sw_s.${name} is now ${RENAMED[name]}`, tok);
			if (at === STYLES.text && name === "bold") this.fail("bold is a font weight, so it's sw_s.font.bold", tok);
			if (!Object.hasOwn(at, name)) this.fail(`${path} has no ${name}${didYouMean(name, Object.keys(at), `${path}.`) || (at === STYLES ? inGroup(name) : "")}`, tok);
			at = at[name];
			path += `.${name}`;
		} while (!at.make && this.is("."));
		if (!at.make && at === STYLES.text && this.tok.t === "num") this.fail("a C name can't start with a digit, so it's sw_s.text._2xl", tok);
		if (!at.make && at === STYLES[path.slice(5)] && STYLES[`${path.slice(5)}_color`] && this.is("("))
			this.fail(`write ${path}.primary, or ${path}_color(role) for a colour in a variable`, tok);
		if (!at.make) {
			const names = Object.keys(at);
			this.fail(`${path} needs one of: ${names.slice(0, 8).join(", ")}${names.length > 8 ? " and so on" : ""}`, tok);
		}
		if (this.is("(") !== !!at.args) this.fail(at.args ? `${path} takes a value: ${path}(${at.color ? "sw_c.primary" : "2"})` : `${path} takes no arguments; write it without ()`, tok);
		const args = at.args ? this.args(tok) : [];
		if (args.length !== (at.args || 0)) this.fail(`${path} takes one argument`, tok);
		if (at.color && (args[0].k === "num" || args[0].k === "style")) this.fail(`${path} takes a theme colour, such as ${path}(sw_c.primary)`, tok);
		return { k: "style", def: at, path, args, line: tok.line };
	}
	postfix(e) {
		for (;;) {
			const { line } = this.tok;
			if (this.take("[")) {
				e = { k: "index", e, i: this.expr(), line };
				this.need("]");
			} else if (this.take(".")) {
				e = { k: "field", e, name: this.name("a field"), line };
			} else if (this.take("->")) {
				e = { k: "field", e: { k: "un", op: "*", e, line }, name: this.name("a field"), line };
			} else if (this.is("++") || this.is("--")) {
				e = { k: "post", op: this.toks[this.i++].v, e, line };
			} else if (this.is("(") && e.k === "id") {
				e = { k: "call", name: e.v, args: this.args(e.tok), line: e.line };
			} else {
				return e;
			}
		}
	}
}

// ---- running it ----

const isNum = (v) => typeof v === "number" || v instanceof Flt;
const num = (v) => (v instanceof Flt ? v.v : v);
const truthy = (v) => (isNum(v) ? num(v) !== 0 : true);

const MATH = {
	sinf: Math.sin, cosf: Math.cos, tanf: Math.tan, sqrtf: Math.sqrt, fabsf: Math.abs, floorf: Math.floor,
	ceilf: Math.ceil, roundf: Math.round, powf: Math.pow, fmodf: (a, b) => a % b, fminf: Math.min, fmaxf: Math.max,
};
const STEPS = 2e6;

class Program {
	// log(text) receives printf output and calls to functions nobody defined.
	constructor(source, log) {
		this.log = log;
		this.globals = new Map();
		this.statics = new Map();
		this.app = { name: "playground", width: 0, height: 0, state: 0, draw: null, poll: null, pollMs: 0, theme: null };
		this.steps = 0;
		const { bare, body, enums } = new Parser(source).program();
		this.scope = [this.globals];
		const put = (name, v, t) => this.globals.set(name, { v, t });
		put("NULL", 0, T.int);
		put("true", 1, T.int);
		put("false", 0, T.int);
		put("M_PI", new Flt(Math.PI), T.double);
		let next = 0;
		for (const { name, value } of enums) {
			next = value ? num(this.eval(value)) : next;
			put(name, next++, T.int);
		}
		if (bare) {
			this.app.draw = (ui) => this.guard(() => {
				this.scope = [this.globals, new Map([["ui", { v: ui, t: ptrTo(T.ui) }]])];
				this.block(body);
			});
			return;
		}
		for (const d of body) {
			if (d.k !== "func") continue;
			if (this.globals.has(d.name)) throw new SwanError(`${d.name} is already defined`, d.line);
			put(d.name, new Fn(d), ptrTo(T.void));
		}
		this.guard(() => {
			for (const d of body) if (d.k === "decl") this.exec(d);
			const main = this.globals.get("main");
			if (main) {
				this.call(main.v, [], main.v.def.line);
				if (!this.app.draw) throw new SwanError("main never calls sw_run with an app that has a draw function", main.v.def.line);
			} else {
				const draw = this.globals.get("draw");
				if (!draw) throw new SwanError("define draw(struct swan_ui *ui, void *data), or write just its statements", body[0]?.line || 1);
				this.app.draw = this.callback(draw.v);
			}
		});
	}
	guard(run) {
		this.steps = 0;
		try {
			return run();
		} catch (e) {
			if (e instanceof RangeError) throw new SwanError("this function calls itself without end", this.line);
			throw e;
		}
	}
	callback(fn) {
		const { params, line } = fn.def;
		return (ui) => this.guard(() => this.call(fn, params.length > 1 ? [ui, this.app.state] : [ui], line));
	}
	run(app, line) {
		const struct = app instanceof Ptr && app.cells[app.i]?.v;
		if (!(struct instanceof Struct) || struct.t.name !== "swan_app") throw new SwanError("sw_run takes a pointer to an app: sw_run(&app)", line);
		const get = (name) => struct.f[name].v;
		if (!(get("draw") instanceof Fn)) throw new SwanError("the app has no .draw function", line);
		const poll = get("poll"), theme = get("theme");
		if (theme && !THEMES.some((t) => t.name === this.string(theme, line)))
			throw new SwanError(`"${this.string(theme, line)}" isn't a theme; use one of: ${THEMES.map((t) => t.name).join(", ")}`, line);
		Object.assign(this.app, {
			name: get("name") ? this.string(get("name"), line) : "playground",
			width: get("width"), height: get("height"), state: get("state"),
			draw: this.callback(get("draw")), pollMs: get("poll_ms"), theme: theme ? this.string(theme, line) : null,
			poll: poll instanceof Fn ? () => this.guard(() => truthy(this.call(poll, [this.app.state], line))) : null,
		});
		return 0;
	}

	// Types and cells.
	sizeOf(t, line) {
		if (t.k === "arr") return this.count(t, line) * this.sizeOf(t.of, line);
		if (t.k === "struct") return this.fields(t, line).reduce((n, f) => n + this.sizeOf(f.t, line), 0);
		return t.size;
	}
	fields(t, line) {
		if (!t.fields) throw new SwanError(`struct ${t.name} isn't defined`, line);
		return t.fields;
	}
	count(t, line) {
		if (t.n === null) throw new SwanError("this array needs a size", line);
		if (typeof t.n === "object") t.n = num(this.eval(t.n));
		if (!(t.n >= 0 && t.n <= 1e6)) throw new SwanError(`an array can't have ${t.n} elements`, line);
		return t.n;
	}
	zero(t, line) {
		if (t.k === "float") return new Flt(0);
		if (t.k === "style") return new Style([]);
		if (t.k === "struct") return new Struct(t, Object.fromEntries(this.fields(t, line).map((f) => [f.name, { v: this.zero(f.t, line), t: f.t }])));
		if (t.k === "arr") return new Arr(Array.from({ length: this.count(t, line) }, () => ({ v: this.zero(t.of, line), t: t.of })), t);
		return 0;
	}
	coerce(v, t, line) {
		switch (t.k) {
		case "int": case "char": case "bool":
			if (v instanceof Style) throw new SwanError("this is a style, but a number is needed", line);
			if (t.k === "bool") return truthy(v) ? 1 : 0;
			if (!isNum(v)) throw new SwanError("this isn't a number", line);
			return t.k === "char" ? Math.trunc(num(v)) & 255 : Math.trunc(num(v)) || 0;
		case "float":
			if (!isNum(v)) throw new SwanError("this isn't a number", line);
			return new Flt(t.size === 4 ? f32(num(v)) : num(v));
		case "style":
			if (!(v instanceof Style)) throw new SwanError("this needs a style, such as sw_s.p(2)", line);
			return v;
		case "struct":
			if (!(v instanceof Struct) || v.t !== t) throw new SwanError(`this needs a struct ${t.name}`, line);
			return this.copy(v);
		case "ptr":
			if (v instanceof Flt || v instanceof Style || v instanceof Struct) throw new SwanError("this needs a pointer", line);
			return v;
		}
		return v;
	}
	copy(v) {
		if (v instanceof Struct) return new Struct(v.t, Object.fromEntries(Object.entries(v.f).map(([n, c]) => [n, { v: this.copy(c.v), t: c.t }])));
		if (v instanceof Arr) return new Arr(v.cells.map((c) => ({ v: this.copy(c.v), t: c.t })), v.t);
		return v;
	}
	init(t, init, line) {
		if (init.k !== "list") {
			if (t.k === "arr") {
				if (init.k !== "str" || t.of.k !== "char") throw new SwanError("an array needs a { } initializer", line);
				const bytes = [...utf8.encode(init.v), 0];
				if (t.n === null) t = { ...t, n: bytes.length };
				const v = this.zero(t, line);
				v.cells.forEach((c, i) => { c.v = bytes[i] || 0; });
				return v;
			}
			return this.coerce(this.eval(init), t, line);
		}
		if (t.k === "arr" || t.k === "struct") {
			if (t.k === "arr" && t.n === null) {
				let at = 0, n = 0;
				for (const { path } of init.items) {
					if (path[0]?.index) at = num(this.eval(path[0].index));
					n = Math.max(n, ++at);
				}
				t = { ...t, n };
			}
			const v = this.zero(t, line);
			let at = 0;
			for (const { path, value } of init.items) {
				let cell;
				const pick = (v, step) => {
					if (step.field !== undefined) {
						if (!(v instanceof Struct) || !v.f[step.field]) throw new SwanError(`there is no field ${step.field}${v instanceof Struct ? didYouMean(step.field, Object.keys(v.f)) : ""}`, value.line);
						at = v.t.fields.findIndex((f) => f.name === step.field);
						return v.f[step.field];
					}
					at = typeof step.index === "number" ? step.index : num(this.eval(step.index));
					return v instanceof Arr ? v.cells[at] : v.f[v.t.fields[at]?.name];
				};
				if (path.length) {
					let into = v, first = 0;
					path.forEach((step, i) => {
						cell = pick(into, step);
						if (!i) first = at;
						into = cell?.v;
					});
					at = first;
				} else {
					cell = pick(v, { index: at });
				}
				if (!cell) throw new SwanError("this initializer has too many values", value.line);
				cell.v = this.init(cell.t, value, value.line);
				at++;
			}
			return v;
		}
		return init.items.length ? this.init(t, init.items[0].value, line) : this.zero(t, line);
	}

	// Strings.
	string(v, line, what = "this") {
		if (typeof v === "string") return v;
		if (v === 0) throw new SwanError(`${what} is NULL; pass a string, such as ""`, line);
		if (v instanceof Ptr && v.cells[v.i]?.t.k === "char") {
			const bytes = [];
			for (let i = v.i; i < v.cells.length && v.cells[i].v; i++) bytes.push(v.cells[i].v);
			return new TextDecoder().decode(new Uint8Array(bytes));
		}
		throw new SwanError(`${what} isn't a string`, line);
	}
	store(p, text, cap, line) {
		if (!(p instanceof Ptr) || p.cells[p.i]?.t.k !== "char") throw new SwanError("this needs a char array to write to", line);
		cap = Math.min(cap, p.cells.length - p.i);
		if (cap < 1) return;
		let bytes = utf8.encode(text), end = Math.min(bytes.length, cap - 1);
		while (end < bytes.length && end && (bytes[end] & 0xc0) === 0x80) end--;
		for (let i = 0; i < end; i++) p.cells[p.i + i].v = bytes[i];
		p.cells[p.i + end].v = 0;
	}
	format(args, line) {
		let i = 1;
		const next = () => {
			if (i >= args.length) throw new SwanError("the format has more % fields than arguments", line);
			return args[i++];
		};
		return this.string(args[0], line, "the format").replace(/%([-+ 0#]*)(\*|\d+)?(?:\.(\*|\d+))?(?:hh|h|ll|l|z|j|t)?([a-zA-Z%])/g, (all, flags, width, precision, type) => {
			if (type === "%") return "%";
			if (width === "*") width = num(next());
			if (precision === "*") precision = num(next());
			const v = next();
			let s;
			if (type === "s") {
				s = this.string(v, line, "a %s argument");
				if (precision !== undefined) s = s.slice(0, precision);
			} else if (type === "c") {
				s = String.fromCharCode(num(v));
			} else if ("feg".includes(type)) {
				if (!(v instanceof Flt)) throw new SwanError(`%${type} needs a float, but the argument is ${isNum(v) ? "an int" : "not a number"}`, line);
				s = type === "g" ? String(Number(v.v.toPrecision(precision ?? 6))) : type === "e" ? v.v.toExponential(precision ?? 6) : v.v.toFixed(precision ?? 6);
			} else if ("diuxX".includes(type)) {
				if (typeof v !== "number") throw new SwanError(`%${type} needs an int, but the argument is ${v instanceof Flt ? "a float" : "not a number"}`, line);
				s = type === "x" ? (v >>> 0).toString(16) : type === "X" ? (v >>> 0).toString(16).toUpperCase() : String(v);
			} else {
				throw new SwanError(`the playground doesn't support ${all} in a format`, line);
			}
			if (type !== "s" && type !== "c" && flags.includes("+") && !s.startsWith("-")) s = `+${s}`;
			if (width === undefined) return s;
			if (flags.includes("-")) return s.padEnd(width);
			if (flags.includes("0") && type !== "s") return /^[-+]/.test(s) ? s[0] + s.slice(1).padStart(width - 1, "0") : s.padStart(width, "0");
			return s.padStart(width);
		});
	}

	// Statements return undefined, "break", "continue" or { value }.
	tick(line) {
		this.line = line;
		if (++this.steps > STEPS) throw new SwanError("this has run for too long; is a loop missing its end?", line);
	}
	block(body) {
		this.scope.push(new Map());
		const depth = this.scope.length;
		for (const s of body) {
			const r = this.exec(s);
			if (r !== undefined) {
				this.scope.length = depth - 1;
				return r;
			}
		}
		this.scope.length = depth - 1;
	}
	exec(s) {
		this.tick(s.line);
		switch (s.k) {
		case "expr": this.eval(s.e); return;
		case "block": return this.block(s.body);
		case "decl":
			for (const d of s.items) this.declare(d);
			return;
		case "if": return truthy(this.eval(s.cond)) ? this.exec(s.then) : s.other ? this.exec(s.other) : undefined;
		case "return": return { value: s.value ? this.eval(s.value) : 0 };
		case "break": case "continue": return s.k;
		case "do":
			do {
				this.tick(s.line);
				const r = this.exec(s.body);
				if (r === "break") return;
				if (typeof r === "object") return r;
			} while (truthy(this.eval(s.cond)));
			return;
		case "for": {
			this.scope.push(new Map());
			const depth = this.scope.length;
			let out;
			if (s.init) this.exec(s.init);
			while (!s.cond || truthy(this.eval(s.cond))) {
				this.tick(s.line);
				const r = this.exec(s.body);
				if (r === "break") break;
				if (typeof r === "object") {
					out = r;
					break;
				}
				if (s.step) this.eval(s.step);
			}
			this.scope.length = depth - 1;
			return out;
		}
		case "switch": {
			const v = num(this.eval(s.value));
			let at = s.body.findIndex((c) => c.k === "case" && c.value && num(this.eval(c.value)) === v);
			if (at < 0) at = s.body.findIndex((c) => c.k === "case" && !c.value);
			if (at < 0) return;
			const r = this.block(s.body.slice(at).filter((c) => c.k !== "case"));
			return r === "break" ? undefined : r;
		}
		case "scope": return this.container(s);
		}
		throw new SwanError(`unsupported statement ${s.k}`, s.line);
	}
	// The macros are for loops that run once: continue closes the block, but
	// break and return leave it open, as they do in C.
	container(s) {
		const [first, ...rest] = s.args.map((a) => this.eval(a));
		const ui = this.ui(first, s);
		if (s.kind === "key") {
			ui.beginKey(this.int(rest[0], s.line), s.line);
		} else if (s.kind === "clip") {
			ui.clipBegin(this.rect(rest[0], s.line), rest.length > 1 ? this.int(rest[1], s.line) : 0, s.line);
		} else {
			ui.begin(s.kind, this.styles(rest, `sw_${s.kind}`, s.line), s.line);
		}
		const r = this.exec(s.body);
		if (r === "break") return;
		if (typeof r === "object") return r;
		if (s.kind === "clip") ui.clipEnd(s.line);
		else ui.end(s.kind, s.line);
	}
	declare(d) {
		const scope = this.scope[this.scope.length - 1];
		const other = this.scope.length === 1 && scope.get(d.name)?.v;
		if (other instanceof Fn)
			throw new SwanError(`${d.name} is both a variable and a function; rename one of them`, Math.max(d.line, other.def.line));
		if (scope.has(d.name) && this.scope.length > 1) throw new SwanError(`${d.name} is already declared here`, d.line);
		if (d.isStatic && this.statics.has(d)) {
			scope.set(d.name, this.statics.get(d));
			return;
		}
		let v = d.init ? this.init(d.type, d.init, d.line) : this.zero(d.type, d.line);
		const cell = { v, t: v instanceof Arr ? v.t : d.type };
		scope.set(d.name, cell);
		if (d.isStatic) this.statics.set(d, cell);
	}

	// Expressions.
	find(name, line) {
		for (let i = this.scope.length - 1; i >= 0; i--) {
			const cell = this.scope[i].get(name);
			if (cell) return cell;
		}
		const names = this.scope.flatMap((s) => [...s.keys()]);
		throw new SwanError(`${name} isn't declared${didYouMean(name, names)}`, line);
	}
	cell(e) {
		switch (e.k) {
		case "id": return this.find(e.v, e.line);
		case "literal": {
			const v = this.init(e.type, e.init, e.line);
			return { v, t: v instanceof Arr ? v.t : e.type };
		}
		case "field": {
			const v = e.e.k === "call" ? this.eval(e.e) : this.cell(e.e).v;
			if (!(v instanceof Struct)) throw new SwanError(v instanceof Ptr ? `use -> to reach ${e.name} through a pointer` : `.${e.name} needs a struct`, e.line);
			if (!v.f[e.name]) throw new SwanError(`struct ${v.t.name || ""} has no ${e.name}${didYouMean(e.name, Object.keys(v.f))}`, e.line);
			return v.f[e.name];
		}
		case "index": case "un": {
			if (e.k === "un" && e.op !== "*") break;
			let p = this.eval(e.e);
			const i = e.k === "index" ? this.int(this.eval(e.i), e.line) : 0;
			if (typeof p === "string") return { v: utf8.encode(p)[i] || 0, t: T.char, constant: true };
			if (p === 0) throw new SwanError("this pointer is NULL", e.line);
			if (!(p instanceof Ptr)) throw new SwanError("this isn't a pointer or an array", e.line);
			const cell = p.cells[p.i + i];
			if (!cell) throw new SwanError(`index ${p.i + i} is outside the array, which has ${p.cells.length} elements`, e.line);
			return cell;
		}
		}
		throw new SwanError("this can't be assigned to", e.line);
	}
	read(cell) {
		return cell.v instanceof Arr ? new Ptr(cell.v.cells) : cell.v;
	}
	assign(cell, v, line) {
		if (cell.constant || cell.v instanceof Arr) throw new SwanError("this can't be assigned to", line);
		cell.v = this.coerce(v, cell.t, line);
		return cell.v;
	}
	arith(op, a, b, line) {
		if (a instanceof Style || b instanceof Style) throw new SwanError(`styles can't be combined with ${op}; list them, or use SW_STYLE(...)`, line);
		if (op === "==" || op === "!=") {
			const same = isNum(a) && isNum(b) ? num(a) === num(b) : a instanceof Ptr && b instanceof Ptr ? a.cells === b.cells && a.i === b.i : a === b;
			return +(same === (op === "=="));
		}
		if (a instanceof Ptr && isNum(b) && (op === "+" || op === "-")) return new Ptr(a.cells, a.i + (op === "+" ? b : -b));
		if (a instanceof Ptr && b instanceof Ptr && op === "-") return a.i - b.i;
		if (!isNum(a) || !isNum(b)) throw new SwanError(`${op} needs numbers`, line);
		const float = a instanceof Flt || b instanceof Flt, x = num(a), y = num(b);
		switch (op) {
		case "<": return +(x < y);
		case ">": return +(x > y);
		case "<=": return +(x <= y);
		case ">=": return +(x >= y);
		}
		if (float) {
			const v = { "+": x + y, "-": x - y, "*": x * y, "/": x / y }[op];
			if (v === undefined) throw new SwanError(`${op} needs whole numbers`, line);
			return new Flt(v);
		}
		if ((op === "/" || op === "%") && y === 0) throw new SwanError("this divides by zero", line);
		switch (op) {
		case "+": return x + y;
		case "-": return x - y;
		case "*": return x * y;
		case "/": return Math.trunc(x / y);
		case "%": return x % y;
		case "&": return x & y;
		case "|": return x | y;
		case "^": return x ^ y;
		case "<<": return x << y;
		case ">>": return x >> y;
		}
	}
	eval(e) {
		switch (e.k) {
		case "num": case "str": case "role": return e.v;
		case "id": case "field": case "index": case "literal": return this.read(this.cell(e));
		case "style": {
			const args = e.args.map((a) => this.eval(a));
			if (args.some((a) => !isNum(a))) throw new SwanError(`${e.path} takes a ${e.def.color ? "theme colour" : "number"}`, e.line);
			return new Style(e.def.make(...args.map(num)));
		}
		case "bundle": return new Style(this.styles(e.args.map((a) => this.eval(a)), "SW_STYLE", e.line));
		case "comma": this.eval(e.a); return this.eval(e.b);
		case "cond": return this.eval(truthy(this.eval(e.cond)) ? e.a : e.b);
		case "cast": return e.type.k === "void" ? this.eval(e.e) : this.coerce(this.eval(e.e), e.type, e.line);
		case "sizeof": {
			if (e.type) return this.sizeOf(e.type, e.line);
			if (e.e.k === "str") return byteLength(e.e.v) + 1;
			if (["id", "field", "index", "un"].includes(e.e.k) && e.e.op !== "&") return this.sizeOf(this.cell(e.e).t, e.line);
			return this.eval(e.e) instanceof Flt ? 8 : 4;
		}
		case "assign": {
			const cell = this.cell(e.left), right = this.eval(e.right);
			return this.assign(cell, e.op ? this.arith(e.op, this.read(cell), right, e.line) : right, e.line);
		}
		case "pre": case "post": {
			const cell = this.cell(e.e), old = this.read(cell);
			const now = this.assign(cell, this.arith(e.op[0], old, 1, e.line), e.line);
			return e.k === "pre" ? now : old;
		}
		case "un": {
			if (e.op === "*") return this.read(this.cell(e));
			if (e.op === "&") {
				if (e.e.k === "index") {
					const p = this.eval(e.e.e);
					if (p instanceof Ptr) return new Ptr(p.cells, p.i + this.int(this.eval(e.e.i), e.line));
				}
				const cell = this.cell(e.e);
				return cell.v instanceof Fn ? cell.v : cell.v instanceof Arr ? new Ptr(cell.v.cells) : new Ptr([cell]);
			}
			const v = this.eval(e.e);
			if (e.op === "!") return +!truthy(v);
			if (!isNum(v)) throw new SwanError(`${e.op} needs a number`, e.line);
			if (e.op === "~") return ~num(v);
			return e.op === "+" ? v : v instanceof Flt ? new Flt(-v.v) : -v;
		}
		case "bin":
			if (e.op === "&&") return +(truthy(this.eval(e.a)) && truthy(this.eval(e.b)));
			if (e.op === "||") return +(truthy(this.eval(e.a)) || truthy(this.eval(e.b)));
			return this.arith(e.op, this.eval(e.a), this.eval(e.b), e.line);
		case "call": return this.invoke(e);
		}
		throw new SwanError("this can't be used as a value", e.line);
	}
	call(fn, args, line) {
		const { def } = fn;
		if (args.length !== def.params.length) throw new SwanError(`${def.name} takes ${def.params.length} arguments, not ${args.length}`, line);
		const saved = this.scope;
		this.scope = [this.globals, new Map(def.params.map((p, i) => [p.name, { v: this.coerce(args[i], p.type, line), t: p.type }]))];
		try {
			const r = this.block(def.body.body);
			return typeof r === "object" && def.type.k !== "void" ? this.coerce(r.value, def.type, line) : 0;
		} finally {
			this.scope = saved;
		}
	}

	// Checked arguments for Swan's calls.
	ui(v, e) {
		if (!(v instanceof UI)) throw new SwanError(`${e.name || `sw_${e.kind}`} needs ui as its first argument`, e.line);
		return v;
	}
	int(v, line) {
		if (!isNum(v)) throw new SwanError("this argument should be a number", line);
		return Math.trunc(num(v));
	}
	rect(v, line) {
		if (!(v instanceof Struct) || v.t.name !== "swan_rect") throw new SwanError("this argument should be a sw_rect", line);
		return { x: v.f.x.v, y: v.f.y.v, w: v.f.w.v, h: v.f.h.v };
	}
	styles(values, call, line) {
		return values.flatMap((v, i) => {
			if (!(v instanceof Style)) throw new SwanError(`${call}: style ${i + 1} isn't a style; use sw_s. or a sw_style variable`, line);
			return v.props;
		});
	}
	makeRect(x, y, w, h) {
		return new Struct(RECT, Object.fromEntries(Object.entries({ x, y, w, h }).map(([n, v]) => [n, { v, t: T.int }])));
	}

	invoke(e) {
		const { name, line } = e;
		for (let i = this.scope.length - 1; i >= 0; i--) {
			const cell = this.scope[i].get(name);
			if (cell?.v instanceof Fn) return this.call(cell.v, e.args.map((a) => this.eval(a)), line);
			if (cell) throw new SwanError(`${name} is a variable here, so it can't be called`, line);
		}
		const args = e.args.map((a) => this.eval(a));
		this.line = line;
		if (name === "sw_run" || name === "swan_run") return this.run(args[0], line);
		if (name === "sw_theme_at") return THEMES[this.int(args[0], line)]?.name || 0;
		if (CALLS[name]) return this.swan(name, this.ui(args[0], e), args.slice(1), line);
		if (MATH[name] || MATH[`${name}f`]) return new Flt((MATH[name] || MATH[`${name}f`])(...args.map(num)));
		switch (name) {
		case "snprintf": {
			const text = this.format(args.slice(2), line);
			this.store(args[0], text, num(args[1]), line);
			return byteLength(text);
		}
		case "printf": case "puts": {
			const text = name === "puts" ? this.string(args[0], line) : this.format(args, line);
			this.log(text.replace(/\n$/, ""));
			return text.length;
		}
		case "strlen": return byteLength(this.string(args[0], line));
		case "strcmp": case "strcasecmp": {
			let [a, b] = args.map((s) => this.string(s, line));
			if (name === "strcasecmp") [a, b] = [a.toLowerCase(), b.toLowerCase()];
			return a < b ? -1 : +(a > b);
		}
		case "strncmp": {
			const [a, b] = args.slice(0, 2).map((s) => this.string(s, line).slice(0, num(args[2])));
			return a < b ? -1 : +(a > b);
		}
		case "strstr": case "strcasestr": {
			let [a, b] = args.map((s) => this.string(s, line));
			const at = name === "strstr" ? a.indexOf(b) : a.toLowerCase().indexOf(b.toLowerCase());
			return at < 0 ? 0 : args[0] instanceof Ptr ? new Ptr(args[0].cells, args[0].i + byteLength(a.slice(0, at))) : a.slice(at);
		}
		case "abs": return Math.abs(num(args[0]));
		case "rand": return Math.floor(Math.random() * 0x7fffffff);
		case "toupper": return String.fromCharCode(num(args[0])).toUpperCase().charCodeAt(0);
		case "tolower": return String.fromCharCode(num(args[0])).toLowerCase().charCodeAt(0);
		}
		// The app's own functions, such as save_settings(), needn't exist here.
		const show = (v) => typeof v === "string" ? `"${v}"` : isNum(v) ? String(num(v)) : v instanceof UI ? "ui" : "…";
		this.log(`${name}(${args.map(show).join(", ")})`);
		return 0;
	}
	swan(name, ui, args, line) {
		const { styles: at } = CALLS[name];
		const styles = at === undefined ? [] : this.styles(args.slice(at), name, line);
		const str = (i) => this.string(args[i], line, "the text"), int = (i) => this.int(args[i], line);
		switch (name) {
		case "sw_spacer": ui.spacer(line); return 0;
		case "sw_label": ui.label(str(0), styles, line); return 0;
		case "sw_btn": {
			const hit = ui.button(str(0), styles, line);
			if (hit) this.log(`"${str(0)}" clicked`);
			return +hit;
		}
		case "sw_input": {
			const buf = args[0], cap = int(1);
			if (typeof buf === "string") throw new SwanError("sw_input edits its text in place, so pass a char array, not a string literal", line);
			if (!(buf instanceof Ptr) || cap < 1) throw new SwanError("sw_input takes a char array and its size: sw_input(ui, buf, sizeof buf)", line);
			if (cap > buf.cells.length - buf.i) throw new SwanError(`sw_input: the capacity is ${cap}, but the buffer holds ${buf.cells.length - buf.i} bytes`, line);
			return +ui.input({ get: () => this.string(buf, line), set: (text) => this.store(buf, text, cap, line) }, cap, styles, line);
		}
		case "sw_input_submitted": return +ui.submitted;
		case "sw_space": ui.space(int(0), int(1), line); return this.makeRect(0, 0, int(0), int(1));
		case "sw_fill": ui.fill(this.rect(args[0], line), int(1), ui.color(int(2), line), line); return 0;
		case "sw_text": ui.text(int(0), int(1), str(2), ui.color(int(3), line)); return 0;
		case "sw_text_width": return Math.ceil(ui.textWidth(str(0), TEXT_PX, false));
		case "sw_text_height": return Math.ceil(ui.textHeight(TEXT_PX));
		case "sw_window_rect": return this.makeRect(0, 0, ui.width, ui.height);
		case "sw_set_theme": return +ui.setTheme(str(0));
		case "sw_theme_name": return (ui.nextTheme || ui.theme).name;
		case "sw_next_theme": {
			const next = THEMES[(THEMES.indexOf(ui.nextTheme || ui.theme) + 1) % THEMES.length].name;
			ui.setTheme(next);
			return next;
		}
		case "sw_tiny": return +ui.tiny();
		case "sw_xs": case "sw_sm": case "sw_md": case "sw_lg": return +(ui.width >= BREAKPOINTS[name]);
		case "sw_div_end": case "sw_key_end": ui.end(name.slice(3, 6), line); return 0;
		case "sw_clip_end": ui.clipEnd(line); return 0;
		}
	}
}
