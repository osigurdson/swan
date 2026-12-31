#!/usr/bin/env python3
"""Compare docs/reference.typ with the public headers.

    reference.py docs/reference.typ include/swan.h include/swan-system.h

Everything public has to be in the first column of a #fns(...), with the arguments
that it has in the header. Prints the styles it names as C, for make check to compile.
"""
import re
import sys
from pathlib import Path

# Calls that differ from the function behind them.
LOOSE = {"sw_task", "sw_text_in_argb", "sw_text_in", "sw_div", "sw_shader_at"}
NAME = r"\b(?:sw|SW)_[A-Za-z0-9]\w*"


def plain(code):
    """With the same spaces everywhere."""
    return re.sub(r" ?([(){},;*]) ?", r"\1", re.sub(r"\s+", " ", code)).strip()


def split(code):
    """The declarations at the top level of C without comments or macros."""
    found, depth, start = [], 0, 0
    for i, c in enumerate(code):
        depth += (c == "{") - (c == "}")
        body = c == "}" and depth == 0 and re.match(r"\s*static inline", code[start:i])
        if (c == ";" and depth == 0) or body:
            found.append(code[start:i + 1].strip())
            start = i + 1
    return found


def name_of(declaration):
    one = plain(declaration)
    for pattern in (rf"^typedef .*\(\*({NAME})\)\(", rf"^typedef .*?({NAME});$",
                    rf"^struct ({NAME})\{{", rf"^[^({{]*?({NAME})\("):
        if m := re.search(pattern, one):
            return m[1]
    return None


def public(header):
    """The declarations and the macros of a header, by name."""
    text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m[0].count("\n"), header, flags=re.S)
    macros = {}
    def macro(m):
        if n := re.match(rf"#\s*define ({NAME})(\([^)]*\))?", m[0]):
            macros[n[1]] = n[2] or ""
        return ""
    text = re.sub(r"^#(?:[^\n]*\\\n)*[^\n]*", macro, text, flags=re.M)
    declared = {}
    for d in split(text):
        if d.startswith("static") or not (name := name_of(d)):
            continue
        # A struct says more than the typedef that announces it.
        if name not in declared or "{" in d:
            declared[name] = d
    return declared, macros


def arguments(declaration):
    """The names of a function's arguments, or None for a type."""
    m = re.match(rf"[^({{]*?{NAME}\((.*)\);$", plain(declaration))
    if not m or declaration.startswith(("typedef", "struct")):
        return None
    found, depth, start = [], 0, 0
    for i, c in enumerate(m[1] + ","):
        depth += (c == "(") - (c == ")")
        if c == "," and depth == 0:
            found.append(m[1][start:i])
            start = i + 1
    names = [re.search(r"\(\*(\w+)\)|(\w+)$", a) for a in found]
    return [n[1] or n[2] for n in names if (n[1] or n[2]) != "void"]


def expected(name, declared):
    """The arguments that a call should have, or None if C can't tell."""
    if call := declared.get(name + "_at") or declared.get(name + "_with"):
        return [a for a in arguments(call)[:-2] if a != "site"] + ["styles..."]
    return arguments(declared[name]) if name in declared else None


def styles(header):
    """The names in sw_s and its groups."""
    text = re.sub(r"/\*.*?\*/", " ", header, flags=re.S)
    body = re.search(r"struct sw__styles \{(.*?)\n\};", text, re.S)[1]
    body = body.replace("SW__ROLES", "")
    names = set(re.findall(r"\(\*(\w+)\)", body))
    body = re.sub(r"\(\*\w+\)\([^)]*\)", "", body)
    return names | set(re.findall(r"\b([a-z_]\w*)\s*(?=[,;])", body)) - {"sw_style"}


def main():
    reference = Path(sys.argv[1]).read_text()
    headers = [Path(p).read_text() for p in sys.argv[2:]]
    declared, macros = {}, {}
    for header in headers:
        d, m = public(header)
        declared |= d
        macros |= m

    wrong, seen = [], set()
    for table in re.findall(r"#fns\((.*?)\n\)", reference, re.S):
        for cell in re.findall(r"^  \[(.*?)\], \[", table, re.M):
            for entry in re.findall(r"`([^`]*)`", cell):
                name, given = re.match(r"(\w+)(?:\((.*)\))?", entry).groups()
                seen.add(name)
                if name not in declared and name not in macros:
                    wrong.append(f"{name}: the headers have no such thing")
                # sw_task is a type and a macro.
                elif given is not None and name not in LOOSE:
                    wanted = expected(name, declared)
                    if wanted is not None and given != ", ".join(wanted):
                        wrong.append(f"{entry} should be {name}({', '.join(wanted)})")
                elif given is None and name in declared and arguments(declared[name]) is not None:
                    wrong.append(f"{name} is a function: it needs its arguments")
    for name in sorted((set(declared) | set(macros)) - seen):
        # Behind a macro that is there, such as sw_btn_at and sw_div_end.
        behind = re.sub(r"(_begin)?_(at|with)$|_(begin|end|bytes)$", "", name)
        if behind == name or behind not in seen:
            wrong.append(f"{name} is missing")
    everything = "\n".join(headers)
    for name in sorted(set(re.findall(NAME, reference))):
        if not name.endswith("_") and not re.search(rf"\b{name}\b", everything):
            wrong.append(f"{name} is mentioned, but the headers don't have it")
    listed = reference.split("// styles", 1)[-1].split("// end of styles")[0]
    for name in sorted(styles(headers[0])):
        if not re.search(rf"\b{name}\b", listed):
            wrong.append(f"sw_s.{name} is missing from the styles")
    if wrong:
        sys.exit("reference.py: " + "\nreference.py: ".join(wrong))

    print('#include "swan-icons.h"\n#include "swan-system.h"\n#include "swan.h"\nvoid reference(void);')
    print("void reference(void) {")
    for use in sorted(set(re.findall(r"\bsw_[sc]\.[a-z0-9_.]*[a-z0-9_]", reference))):
        print(f"(void){use};")
    print("}")


if __name__ == "__main__":
    main()
