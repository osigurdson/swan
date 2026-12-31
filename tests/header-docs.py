#!/usr/bin/env python3
"""Check the comments in the public headers, and that swan agent docs finds them all.

    header-docs.py cli/swan include/swan.h include/swan-system.h include/swan-icons.h

AGENTS.md has the rules for these comments.
"""
import re
import subprocess
import sys
from pathlib import Path

from reference import public

LONGEST = 230  # of a first sentence, which is all that a topic's list has


def main():
    swan = Path(sys.argv[1]).resolve()
    names, topics, wrong = set(), [], []
    for path in map(Path, sys.argv[2:]):
        text = path.read_text()
        if text.count("@{") != text.count("@}"):
            wrong.append(f"{path.name}: a group isn't closed")
        topics += re.findall(r"@defgroup (\w+)", text)
        if path.name == "swan-icons.h":
            continue
        text = re.sub(r"/\*\* @cond \*/.*?/\*\* @endcond \*/", "", text, flags=re.S)
        for comment in re.findall(r"^ *(/\*(?!\*).*)", text, re.M):
            wrong.append(f"{path.name}: start this with /**, or put it in a @cond: {comment}")
        declared, macros = public(text)
        # Behind a macro, such as sw_key_begin and sw_task_at.
        for name in (set(declared) | set(macros)) - {"SWAN_SWAN_H", "SWAN_SYSTEM_H"}:
            if re.sub(r"_(at|with|begin|bytes)$", "", name) not in set(macros) - {name}:
                names.add(name)
        if body := re.search(r"struct sw__styles \{(.*?)\n\};", text, re.S):
            code = re.sub(r"/\*.*?\*/", "", body[1], flags=re.S)
            # A union's names are members, and those of a struct aren't.
            code = re.sub(r"union \{(.*?)\};", r"\1", code, flags=re.S)
            code = re.sub(r"\{.*?\}", "", code, flags=re.S)
            names |= {f"sw_s.{n}" for n in re.findall(r"\(\*(\w+)\)", code)}
            code = re.sub(r"\(\*\w+\)\([^)]*\)", "", code)
            names |= {f"sw_s.{n}" for n in re.findall(r"(\w+)\s*[,;]", code)} - {"sw_s.sw_style"}

    # The examples use this checkout.
    listed = subprocess.run([swan, "agent", "docs", *topics], cwd=swan.parent.parent / "examples",
                            check=True, stdout=subprocess.PIPE, text=True).stdout
    calls = set(re.findall(r"\bsw_s\.\w+|\b(?:sw|SW)_\w+",
                           "\n".join(line for line in listed.splitlines() if not line.startswith(" "))))
    for name in sorted(names - calls):
        wrong.append(f"{name} has no comment of its own above it, or isn't in a topic")
    for call, brief in re.findall(r"^(\S.*)\n((?:    .*\n)+)", listed, re.M):
        brief = " ".join(brief.split())
        if len(brief) > LONGEST:
            wrong.append(f"{call}: the first sentence is too long: {brief}")
        if "SW__" in call or "#" in call:
            wrong.append(f"swan agent docs can't tell how to call {call}")
        if re.match(r"(The same|As above|Like the)\b", brief):
            wrong.append(f"{call}: the first sentence has to make sense alone: {brief}")
    if wrong:
        sys.exit("header-docs.py: " + "\nheader-docs.py: ".join(wrong))


if __name__ == "__main__":
    main()
