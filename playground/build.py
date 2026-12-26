#!/usr/bin/env python3
"""Join playground/src and playground/vendor into one offline page,
playground/index.html. Run it after editing either."""
import base64
from pathlib import Path

here = Path(__file__).parent
src, vendor = here / "src", here / "vendor"
read = lambda path: path.read_text()
script = lambda text: text.replace("</script", "<\\/script")

font = base64.b64encode((vendor / "swan-mono.woff2").read_bytes()).decode()
fonts = here.parent / "fonts"
notices = "/*! Third-party notices for this page.\n\n" + "\n\n".join(
    f"---- {path.name} ----\n\n" + read(path) for path in (
        fonts / "OFL.txt", fonts / "NERD-FONTS-LICENSE.txt",
        here.parent / "third_party/themes/THEMES-LICENSES.txt")).replace("*/", "* /") + "*/\n"
licence = "/*! CodeMirror 5\n" + read(vendor / "codemirror-LICENSE") + "*/\n"
parts = {
    "css": read(vendor / "codemirror.css") + read(src / "style.css").replace("{{font}}", font),
    "vendor": script(licence + read(vendor / "codemirror.js")),
    "js": script('"use strict";\n' + notices + "\n".join(
        read(src / f"{name}.js") for name in ("themes", "engine", "api", "interp", "examples", "app"))),
}
page = read(src / "page.html")
for name, text in parts.items():
    page = page.replace("{{" + name + "}}", text)
out = here / "index.html"
out.write_text(page)
print(f"{out}: {len(page) // 1024} KB")
