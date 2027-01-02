#!/usr/bin/env python3
"""Run the checks of one suite with CBMC, and say exactly what they covered.

Usage: run.py canvas     (make verify-canvas)

Four kinds of check, which all have to come out as expected:
- prove: no input that the harness allows breaks an assertion or overflows.
- reach: each __CPROVER_cover of the harness can happen, so that a proof isn't
  about nothing.
- probe: without the contract it fails, and only as described here.
- mutant: with a mistake put in a copy of the source, an assertion of the harness
  fails. The source itself is never changed.

Anything else is a failure: a timeout, an error, a function without a body, or an
assertion that CBMC didn't report on. CBMC's output, the report and the mutated
copies go in .build/verify/SUITE. Nothing is skipped without saying so.
"""
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
VERSION = "5.95.1"
TIMEOUT = 60  # seconds for each check
TARGET = ["-Isrc/core", "--c11", "--arch", "x86_64", "--os", "linux"]
SAFETY = [
    "--signed-overflow-check", "--conversion-check", "--bounds-check",
    "--pointer-check", "--pointer-overflow-check", "--pointer-primitive-check",
    "--undefined-shift-check", "--div-by-zero-check",
    "--unwind", "1", "--unwinding-assertions", "--drop-unused-functions",
]
SCOPE = """\
ABI: x86_64 Linux, 32-bit int. Floats: IEEE 754, rounding to nearest, without
-ffast-math. Memory: one thread. Solver: MiniSat, as built into CBMC. Bounds:
none needed, as the checked code has no loops. Trusted: CBMC, its models of
fminf, fmaxf, fabs and fabsf, and the compiler that builds Swan."""

HARNESS = "verify/canvas-bounds.c"
CANVAS = "src/core/canvas.c"
SUITES = {"canvas": {
    "harness": HARNESS,
    "source": CANVAS,
    "checks": [
        ("prove", "check_columns", "canvas_bounds returns exactly the columns "
         "that are in the canvas, r, and the limit and clip in use. Assumes: "
         "x + w and y + h fit in an int for r, and for limit and clip in use."),
        ("prove", "check_rows", "The same for rows, with the same assumption."),
        ("prove", "check_rect", "canvas_rect gives what canvas_bounds assumes, "
         "for any four floats, infinite ones and NaN included."),
        ("reach", "reach_bounds", "All kinds of overlap are among those inputs."),
        ("reach", "reach_rect", "So are floats that no int can hold."),
        # Every failure has to match the pattern.
        ("probe", "probe_bounds", "Without the assumption, canvas_bounds "
         "overflows, in its sums of a start and a size only.",
         r"canvas_bounds\.overflow\.\d+ .* signed \+ in (r|c)\.(x \+ (r|c)\.w|y \+ (r|c)\.h)$"),
        # The text has to be in the source exactly once.
        ("mutant", "check_columns", "The first column is lost.",
         "int x0 = r.x < 0 ? 0 : r.x;", "int x0 = r.x < 0 ? 1 : r.x;"),
        ("mutant", "check_columns", "A clip lets one more column through.",
         "struct rect c = canvas->clip;\n        x0 = x0 > c.x ? x0 : c.x;",
         "struct rect c = canvas->clip;\n        x0 = x0 >= c.x ? x0 : c.x - 1;"),
        ("mutant", "check_rows", "The last row is lost.",
         "y1 > y0 ? y1 - y0 : 0", "y1 > y0 ? y1 - y0 - 1 : 0"),
        ("mutant", "check_rect", "Edges that are too far are not stopped.",
         "    v = fminf(fmaxf(v, -(float)CANVAS_FAR), (float)CANVAS_FAR);\n", ""),
    ],
    "unchecked": """\
Callers that add to a rectangle from canvas_rect, and aren't checked:
- paint_edge, paint_field and paint_textarea take a border off its sides. That
  needs a border of less than 2^29 pixels.
- paint_lines, paint_input, paint_textarea and paint_node_title place text at
  a multiple of its height or width. It takes hundreds of megabytes of text for
  that to overflow.
- intersect in ui.c, which makes the limit, has the same sums and the same
  assumption. paint_reach gives it a path's box with the line's width added,
  which overflows from a width of about 2^29.
Callers that don't use canvas_rect: path_draw keeps its box on the canvas,
sw_canvas_fill works in 64 bits, and the title bar's are small.
Not checked at all: that pixels are written inside the buffer, and rounded corners.""",
}}


# Copies that CBMC makes, and what canvas_bounds doesn't read.
UNREAD = r"return_value_|tmp_|.*\$|canvas\.(pixels|clip_corners)|(limit|clip)\.|far$"


def fail(text):
    sys.exit("verify: " + text)


def find_cbmc():
    cbmc = os.environ.get("CBMC", "cbmc")
    found = shutil.which(cbmc)
    how = ("See verify/README.md: on Ubuntu 24.04 it is sudo apt-get install cbmc, "
           "and elsewhere it runs in a container. CBMC=PATH uses another copy.")
    if not found:
        fail(f"{cbmc} isn't installed, and this needs CBMC {VERSION}. {how}")
    said = subprocess.run([found, "--version"], capture_output=True, text=True).stdout
    if said.split(" ")[0].strip() != VERSION:
        fail(f"{found} is CBMC {said.strip()}, and this needs {VERSION}. {how}")
    return found


def run(command, out):
    """Run it, with its output in a file. Returns its status, or None after a
    timeout, and the seconds, CPU seconds and peak megabytes it took."""
    start = time.monotonic()
    with open(out, "wb") as f:
        child = subprocess.Popen(command, cwd=ROOT, stdout=f, stderr=subprocess.STDOUT)
        while True:
            pid, status, used = os.wait4(child.pid, os.WNOHANG)
            if pid:
                break
            if time.monotonic() - start > TIMEOUT:
                child.kill()
                _, _, used = os.wait4(child.pid, 0)
                status = None
                break
            time.sleep(0.01)
    child.returncode = 0  # it has been waited for
    cost = time.monotonic() - start, used.ru_utime + used.ru_stime, used.ru_maxrss / 1024
    return None if status is None else os.waitstatus_to_exitcode(status), cost


def inputs(trace, entry):
    """The values that the harness's own variables had at the end."""
    values = {}
    for step in trace:
        if (step.get("stepType") == "assignment" and not step.get("hidden") and
                step.get("assignmentType") == "variable" and
                step.get("sourceLocation", {}).get("function") == entry):
            data = step.get("value", {}).get("data")
            if data is not None and not re.match(UNREAD, step["lhs"]):
                values[step["lhs"]] = data
    return " ".join(f"{k}={v}" for k, v in values.items())


def expected_count(harness, entry, macro):
    """How many of them the function in the harness has."""
    text = re.sub(r"/\*.*?\*/", "", (ROOT / harness).read_text(), flags=re.S)
    body = re.search(r"^void " + entry + r"\(void\) \{\n(.*?)^\}", text, re.S | re.M)
    if not body:
        fail(f"{harness} has no {entry}")
    return len(re.findall(r"\b" + macro + r"\(", body[1]))


def judge(kind, check, harness, output, status):
    """Returns whether it came out as expected, a summary, and counterexamples."""
    entry = check[1]
    if status is None:
        return False, f"inconclusive: no answer in {TIMEOUT} s", []
    try:
        said = json.loads(output.read_text())
    except ValueError:
        return False, f"inconclusive: CBMC ended with {status} and no result", []
    messages = [m.get("messageText", "") for m in said]
    for m in messages:
        body = re.search(r"no body for (?:function|callee) '?([\w$]+)", m)
        if body and not body[1].startswith("nondet_"):
            return False, f"inconclusive: {body[1]} has no body", []

    if kind == "reach":
        goals = [g for m in said for g in m.get("goals", [])
                 if g["sourceLocation"]["function"] == entry]
        want = expected_count(harness, entry, "__CPROVER_cover")
        missed = [f"line {g['sourceLocation']['line']} can't happen"
                  for g in goals if g["status"] != "satisfied"]
        if status or not want or len(goals) != want:
            return False, f"inconclusive: {len(goals)} of {want} goals reported", []
        return not missed, f"{want - len(missed)} of {want} goals reached", missed

    results = [r for m in said for r in m.get("result", [])]
    bad = [r for r in results if r["status"] != "SUCCESS"]
    if status not in (0, 10) or any(r["status"] != "FAILURE" for r in bad) or \
            (status == 10) != bool(bad):
        return False, f"inconclusive: CBMC ended with {status}", []
    own = [r for r in results if r["property"].startswith(entry + ".assertion.")]
    want = expected_count(harness, entry, "__CPROVER_assert")
    if len(own) != want or (kind != "probe" and not want):
        return False, f"inconclusive: {len(own)} of {want} assertions reported", []
    found = [f"{r['property']} {r['description']}" for r in bad]
    shown = [f"{text}\n    {inputs(r.get('trace', []), entry)}"
             for r, text in zip(bad, found)]
    if kind == "prove":
        return not bad, f"{len(results) - len(bad)} of {len(results)} properties hold", shown
    if kind == "probe":
        other = [text for text in found if not re.match(check[3], text)]
        if other:
            return False, "it fails in another way", shown
        return bool(bad), f"fails as expected, {len(bad)} times" if bad else \
            "it holds: the assumption isn't needed", shown[:1]
    caught = [s for r, s in zip(bad, shown) if r in own]
    return bool(caught), "caught" if caught else "not caught", caught[:1]


def mutate(source, old, new, folder):
    text = (ROOT / source).read_text()
    if text.count(old) != 1:
        fail(f"a mutant's text is in {source} {text.count(old)} times, not once. "
             f"Update it in verify/run.py:\n{old}")
    folder.mkdir(parents=True)
    copy = folder / Path(source).name
    copy.write_text(text.replace(old, new))
    return str(copy.relative_to(ROOT))


def revision():
    if not shutil.which("git"):
        return "unknown"
    # In a container the checkout can be someone else's, which git refuses otherwise.
    git = lambda *a: subprocess.run(["git", "-c", f"safe.directory={ROOT}", *a],
                                    cwd=ROOT, capture_output=True, text=True)
    at = git("rev-parse", "HEAD")
    if at.returncode:
        return "unknown"
    changed = git("status", "--porcelain").stdout.strip()
    return at.stdout.strip() + (" with uncommitted changes" if changed else "")


def main():
    if len(sys.argv) != 2 or sys.argv[1] not in SUITES:
        fail("usage: verify/run.py " + "|".join(SUITES))
    name = sys.argv[1]
    suite = SUITES[name]
    cbmc = find_cbmc()
    out = ROOT / ".build/verify" / name
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)

    lines = [f"Suite: {name}", f"Revision: {revision()}", f"CBMC: {VERSION}", SCOPE, ""]
    print("\n".join(lines))
    failed = 0
    total = [0, 0, 0]
    for i, check in enumerate(suite["checks"], 1):
        kind, entry, says = check[:3]
        label = f"{i}-{kind}-{entry}"
        source = suite["source"]
        if kind == "mutant":
            source = mutate(source, *check[3:], out / label)
        options = ["--cover", "cover"] if kind == "reach" else \
            SAFETY + ["--trace"]
        command = [cbmc, suite["harness"], source, "--function", entry, *TARGET, *options]
        output = out / f"{label}.json"
        status, cost = run(command + ["--json-ui"], output)
        good, summary, shown = judge(kind, check, suite["harness"], output, status)
        failed += not good
        total = [total[0] + cost[0], total[1] + cost[1], max(total[2], cost[2])]
        text = [f"{'ok  ' if good else 'FAIL'} {kind} {entry}: {summary} "
                f"({cost[0]:.2f} s, {cost[1]:.2f} s CPU, {cost[2]:.0f} MB)", f"  {says}"]
        text += ["  " + s for s in shown]
        # For what has a counterexample to look at, and for what went wrong.
        if shown or not good:
            text.append("  again: " + shlex.join(command))
        lines += text
        print("\n".join(text), flush=True)
    end = ["", suite["unchecked"], "",
           f"{'FAILED: ' + str(failed) if failed else 'ok'}, {len(suite['checks'])} checks, "
           f"{total[0]:.1f} s, {total[1]:.1f} s CPU, at most {total[2]:.0f} MB"]
    print("\n".join(end))
    (out / "report.txt").write_text("\n".join(lines + end) + "\n")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
