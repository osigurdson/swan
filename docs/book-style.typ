// The look of the Swan book: LaTeX's book class on a smaller page. Its fonts are in fonts/ or
// built into Typst.

#let ink = rgb("#2C3350")
#let sun = rgb("#FFE3A0")
#let link-blue = rgb("#000080")
#let small(body) = { set text(size: 9.5pt); body }
#let picture(name, width) = box(stroke: 0.4pt, inset: 3pt, image("figures/" + name + ".png", width: width))

// A screenshot with a caption. They are rendered at 3x, so at a scale of 0.25 one logical
// pixel is 0.75pt, as in CSS.
#let shot(name, pixels, caption, scale: 0.25) = [
  #figure(picture(name, pixels * scale * 1pt), caption: caption)#label("fig:" + name)
]

// Something beside a screenshot. Every one has the same width, so that they line up.
#let beside(body, name, with-next: false) = block(breakable: false, sticky: with-next, above: 1.2em, below: 1.5em, grid(
  columns: (1fr, auto), column-gutter: 11pt, align: horizon, body, picture(name, 124pt),
))
#let banded(code, changed) = {
  show raw.line: it => if it.number in changed {
    box(width: 100%, fill: sun, outset: (x: 5pt, y: 0.36em), it.body)
  } else { it.body }
  raw(code, lang: "c", block: true)
}
#let lines-of(file, first, last) = {
  let lines = read(file).trim("\n", at: end).split("\n")
  lines.slice(first - 1, if last == none { lines.len() } else { last }).join("\n")
}

// An edit and its result: lines first to last of a file, with a band on the changed line.
#let edit(file, first, last, changed, pixels, name) = beside(
  banded(lines-of(file, first, last), (changed - first + 1,)), name,
)
// The same for a file in tutorial/steps, which holds the lines to show after a comment.
// The changed lines are counted from the top of the file. With with-next, it stays on the
// page of what follows.
#let step(name, picture: none, with-next: false, ..changed) = beside(
  banded(lines-of("tutorial/steps/" + name + ".c", 2, none), changed.pos().map(n => n - 1)),
  "step-" + if picture == none { name } else { picture },
  with-next: with-next,
)
// What a step looks like next, such as after a click.
#let after(name, body) = beside(body, "step-" + name)

// A file, or some lines of it, with the file's name above.
#let listing(file, lines: (1, none), name: none, lang: "c", id) = [
  #figure(
    raw(lines-of(file, ..lines), lang: lang, block: true),
    kind: "listing", supplement: [Listing],
    caption: raw(if name == none { file } else { name }),
  )#label("lst:" + id)
]

// Pictures side by side across the page, each with a name below or none.
#let gallery(columns: 3, width, ..pictures) = block(breakable: false, above: 1.4em, below: 1.6em, grid(
  columns: (1fr,) * columns, row-gutter: 11pt, align: center,
  ..pictures.pos().map(((name, ..label)) => {
    picture(name, width)
    if label.len() > 0 { block(above: 5pt, small(raw(label.first()))) }
  }),
))

// A table in LaTeX's manner: no lines but the one under the heads, if it has any.
#let columns-of(columns, heads: none, breakable: false, ..cells) = {
  set text(size: 9.5pt)
  set par(justify: false, leading: 0.5em)
  show table: set align(left)
  block(breakable: breakable, above: 1.3em, below: 1.5em, width: 100%, align(center, table(
    columns: columns, stroke: none, align: left, inset: (x: 6pt, y: 3.8pt),
    ..if heads != none { (table.header(..heads.map(strong), table.hline(stroke: 0.4pt)),) },
    ..cells,
  )))
}

// The number alone, for "Chapter 4", as a link.
#let num(target) = { set text(fill: link-blue); ref(target, supplement: []) }

// A paragraph that stays on the page of the code after it. One that ends with a colon does
// so by itself.
#let lead(body) = block(width: 100%, sticky: true, above: 1.15em, below: 1.15em, body)
// Whether a paragraph ends with a colon.
#let leads-in(body) = {
  if body.has("children") {
    let parts = body.children.filter(part => part != [ ])
    parts.len() > 0 and leads-in(parts.last())
  } else if body.has("text") { body.text.ends-with(":") } else { false }
}

#let is-numbered = heading.where(numbering: "1.1").or(heading.where(numbering: "A.1"))
#let appendices(body) = {
  counter(heading).update(0)
  set heading(numbering: "A.1", supplement: "Appendix")
  body
}
// Figures and listings count from 1 in each chapter, as 4.1 or A.1.
#let in-chapter(n) = {
  let chapter = query(heading.where(level: 1).before(here())).last()
  numbering(chapter.numbering, counter(heading).get().first(), n)
}

#let theme-rule(scope, color, style: "") = (
  "<dict><key>scope</key><string>" + scope + "</string><key>settings</key><dict>"
  + "<key>foreground</key><string>" + color + "</string>"
  + "<key>fontStyle</key><string>" + style + "</string></dict></dict>"
)
// Code is dark on a light panel; what you type in a terminal is light on dark.
#let listings(body) = [
#set raw(tab-size: 4, theme: bytes(
  "<?xml version=\"1.0\" encoding=\"UTF-8\"?><plist version=\"1.0\"><dict>"
  + "<key>name</key><string>book</string><key>settings</key><array>"
  // The first entry is the theme's defaults, not a rule.
  + "<dict><key>settings</key><dict><key>foreground</key><string>#000000</string></dict></dict>"
  + ("keyword.control", "keyword.operator.word", "storage", "support.type")
    .map(scope => theme-rule(scope, "#6A4FB0")).join()
  + theme-rule("comment", "#6A7190", style: "italic")
  + theme-rule("string", "#2C7A5B")
  + theme-rule("constant.numeric", "#C2505A")
  + "</array></dict></plist>"
))
// Without calt, which would draw -> as an arrow.
#show raw: set text(font: "JetBrains Mono", features: (calt: 0))
#show raw.where(block: true): it => {
  let typed = it.lang == "console"
  set text(size: 8pt, fill: if typed { rgb("#F3F1FA") } else { ink })
  set par(leading: 0.68em)
  show raw.line: line => if typed and line.text.starts-with("$ ") {
    text(fill: rgb("#FFC98F"), "$ ") + line.text.slice(2)
  } else { line }
  block(
    width: 100%, inset: (x: 10pt, y: 9pt), above: 1.4em, below: 1.6em,
    stroke: if not typed { 0.4pt + rgb("#C4C5C9") },
    fill: if typed { rgb("#343B63") } else { rgb("#F5F6FB") },
    breakable: it.lines.len() > 40, // only long programs may split across pages
    // A line that is a little too long makes the text smaller, down to 7pt. Past that it
    // wraps. Long programs are a little smaller too.
    layout(room => {
      let longest = calc.max(..it.lines.map(line => line.text.clusters().len()))
      let fits = room.width / (longest * 0.6)
      let normal = if it.lines.len() > 40 { 7.4pt } else { 8pt }
      set text(size: if fits < 7pt { normal } else { calc.min(normal, fits) })
      it
    }),
  )
}

#body
]

#let chapters-to(page) = query(heading.where(level: 1)).filter(h => h.location().page() <= page)

#let book(body) = [
#set document(title: "Swan", description: "Small, fast Wayland apps in plain C")
// The page number is at the foot where a chapter or the contents open, and at the head
// after that, with the chapter's name in slanted capitals on left-hand pages.
#let opening-page(page) = {
  let chapters = chapters-to(page)
  let contents = query(<contents>).first().location().page()
  if chapters.len() == 0 { contents } else { chapters.last().location().page() }
}
#set page(
  width: 7.5in, height: 9.25in, margin: (x: 66pt, top: 72pt, bottom: 60pt),
  header: context {
    let page = here().page()
    if page > opening-page(page) {
      let number = counter(std.page).display()
      if calc.even(page) {
        let chapters = chapters-to(page)
        let name = if chapters.len() == 0 [Contents] else {
          let chapter = chapters.last()
          let n = counter(heading).at(chapter.location()).first()
          [#chapter.supplement #numbering(chapter.numbering.first(), n). #h(0.3em) #chapter.body]
        }
        [#number #h(1fr) _#upper(name)_]
      } else [#h(1fr) #number]
    }
  },
  footer: context if here().page() == opening-page(here().page()) {
    align(center, counter(page).display())
  },
)
#set text(font: "New Computer Modern", size: 10.5pt, lang: "en", overhang: false)
#set par(justify: true, leading: 0.62em, spacing: 1.15em)
#show par: it => if leads-in(it.body) { lead(it) } else { it }
#set list(indent: 0.8em, body-indent: 0.6em, spacing: 1em)
#set enum(indent: 0.8em, body-indent: 0.6em, spacing: 0.9em)
#set terms(hanging-indent: 1.8em, spacing: 0.95em)
#show link: it => if type(it.dest) == str { text(fill: link-blue, it) } else { it }

#show: listings
// Names in the text are in LaTeX's typewriter font. Raw text starts at 0.8em.
#show raw.where(block: false): set text(font: "LMMono10", size: 1.25em, ligatures: false)
// Break them at spaces, not inside --flags. Long paths may still break anywhere.
#show raw.where(block: false): it => if it.text.contains("-") {
  it.text.split(" ").map(word => if word.len() < 24 { box(word) } else { word }).join(" ")
} else { it }

#set figure(numbering: in-chapter)
#show figure: set block(above: 1.5em, below: 1.6em)
#show figure.where(kind: "listing"): set block(breakable: true)
#show figure.where(kind: "listing"): set figure.caption(position: top)
#show figure.where(kind: "listing"): it => {
  set align(left)
  block(above: 1.5em, below: 0.75em, width: 100%, sticky: true, align(center, it.caption))
  it.body
}

#set heading(numbering: "1.1", supplement: "Chapter")
#show heading.where(level: 1): it => {
  pagebreak(weak: true)
  counter(figure.where(kind: image)).update(0)
  counter(figure.where(kind: "listing")).update(0)
  set par(justify: false)
  v(36pt)
  block(below: 25pt, text(size: 20.7pt)[#it.supplement #counter(heading).display()])
  block(below: 32pt, text(size: 24.9pt, it.body))
}
#show heading.where(level: 2).or(heading.where(level: 3)): it => {
  let section = it.level == 2
  set text(size: if section { 14pt } else { 11.5pt })
  set par(justify: false)
  block(
    above: if section { 24pt } else { 17pt }, below: if section { 13pt } else { 10pt }, sticky: true, {
      if it.numbering != none {
        counter(heading).display()
        h(0.9em)
      }
      it.body
    },
  )
}

// The title page.
#page(header: none, footer: none)[
  #set align(center)
  #v(1fr)
  #image("figures/swan-logo.pdf", width: 150pt)
  #block(above: 20pt, below: 18pt, text(size: 24.9pt, weight: "bold")[Swan])
  #block(text(size: 14pt)[Small, fast Wayland apps in plain C])
  #v(2fr)
]

// The contents.
#[
  #v(36pt)
  #block(below: 32pt, text(size: 24.9pt, weight: "bold")[Contents]) <contents>
  #show outline.entry.where(level: 1): set block(above: 1.5em)
  #show outline.entry.where(level: 1): set text(weight: "bold")
  #show outline.entry.where(level: 1): set outline.entry(fill: none)
  #outline(title: none, target: is-numbered, indent: auto)
]

#body
]
