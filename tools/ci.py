#!/usr/bin/env python3
"""Run .github/workflows/ci.yml here, in a container like GitHub's machine.

Usage: ci.py [COMMIT]     (make ci; without a commit, the one checked out)

The steps come from the workflow itself and run as GitHub runs them: one after
another, in one fresh checkout, each with bash -e, until one fails. The checkout
is like that of actions/checkout: one commit, without tags or history, so what
isn't committed isn't tested. Anything in the workflow that this doesn't know
stops it, so that it can't leave out a step without saying so.

What differs from GitHub:
- The kernel is this computer's, and so are the processors.
- It starts from plain Ubuntu with git, curl and sudo. GitHub's machine has much more
  installed, so something missing from the workflow's packages can fail here only.
- sysctl changes nothing, as that would be this computer's kernel. For the one setting
  the workflow makes, it checks that the container already allows the same.

Downloaded packages are kept in two volumes, swan-ci-apt and swan-ci-pip. They are
still looked up and installed each time.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
WORKFLOW = ".github/workflows/ci.yml"
IMAGES = {"ubuntu-24.04": "docker.io/library/ubuntu:24.04"}
CHECKOUT = "actions/checkout@v4"

CONTAINERFILE = r"""
FROM @IMAGE@
RUN rm -f /etc/apt/apt.conf.d/docker-clean \
 && apt-get update \
 && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    ca-certificates curl git sudo \
 && useradd -m -u 1001 -s /bin/bash runner \
 && echo 'runner ALL=(ALL) NOPASSWD:ALL' >/etc/sudoers.d/runner \
 && mkdir -p /home/runner/work/_temp /home/runner/work/swan /home/runner/.cache/pip \
 && chown -R runner:runner /home/runner
COPY sysctl /usr/local/sbin/sysctl
USER runner
"""

# sudo looks in /usr/local/sbin first, so the workflow gets this one.
SYSCTL = r"""#!/bin/sh
if [ "$*" != "-w kernel.apparmor_restrict_unprivileged_userns=0" ]; then
	echo "make ci can't do this, as it would change this computer: sysctl $*" >&2
	exit 1
fi
if ! runuser -u runner -- unshare --user --map-root-user --mount true; then
	echo "this container doesn't allow user namespaces, as GitHub would now" >&2
	exit 1
fi
echo "make ci: user namespaces are allowed already"
"""

# What GitHub's runner does between the steps.
DRIVER = r"""
set -u
cp -R /ci/checkout "$GITHUB_WORKSPACE"
cd "$GITHUB_WORKSPACE"
: >"$GITHUB_PATH"
: >"$GITHUB_ENV"
for step in /ci/steps/*.sh; do
	name=$(cat "${step%.sh}.name")
	printf '\n=== %s\n' "$name"
	start=$SECONDS
	if ! bash -e "$step" </dev/null; then
		printf '\n=== FAILED: %s\n' "$name"
		exit 1
	fi
	printf '=== ok, %d s\n' $((SECONDS - start))
	if [ -s "$GITHUB_ENV" ]; then
		echo "make ci doesn't know GITHUB_ENV yet; see tools/ci.py" >&2
		exit 1
	fi
	while IFS= read -r dir; do PATH=$dir:$PATH; done <"$GITHUB_PATH"
	: >"$GITHUB_PATH"
	export PATH
done
"""


def stop(message):
    sys.exit(f"make ci: {message}")


def read_workflow(text):
    """The machine and the (name, script) steps of the one job. Reads only the YAML
    that the workflow uses, and stops at any other."""
    lines = [(i, line.rstrip()) for i, line in enumerate(text.splitlines(), 1)]
    start = next((k for k, (_, line) in enumerate(lines) if line == "jobs:"), None)
    if start is None:
        stop(f"{WORKFLOW} has no jobs")
    machine, steps, jobs, k, in_steps = None, [], 0, start + 1, False
    while k < len(lines):
        number, line = lines[k]
        k += 1
        if not line or line.lstrip().startswith("#"):
            continue
        if re.fullmatch(r"  [\w-]+:", line):
            jobs += 1
        elif m := re.fullmatch(r"    runs-on: (\S+)", line):
            machine = m[1]
        elif line == "    steps:":
            in_steps = True
        elif in_steps and (m := re.fullmatch(r"      (- |  )(name|uses|run): (.+)", line)):
            if m[1] == "- ":
                steps.append({})
            key, value = m[2], m[3]
            if value == "|":
                block = []
                while k < len(lines) and (not lines[k][1] or lines[k][1].startswith(" " * 10)):
                    block.append(lines[k][1][10:])
                    k += 1
                value = "\n".join(block)
            elif value[0] in "'\"|>&*!{[" or " #" in value:
                stop(f"{WORKFLOW}:{number}: can't read this value yet; see tools/ci.py")
            if key in steps[-1] or "${{" in value:
                stop(f"{WORKFLOW}:{number}: can't do this yet; see tools/ci.py")
            steps[-1][key] = value
        else:
            stop(f"{WORKFLOW}:{number}: doesn't know this line yet; see tools/ci.py:\n{line}")
    if jobs != 1 or machine not in IMAGES:
        stop(f"{WORKFLOW} must have one job, on one of: {', '.join(IMAGES)}")
    if not steps or steps[0] != {"uses": CHECKOUT}:
        stop(f"the first step must be {CHECKOUT}, with no options")
    for step in steps[1:]:
        if "uses" in step or "run" not in step:
            stop(f"can only do steps with run: {step}")
    return machine, [(s.get("name", s["run"].split("\n")[0]), s["run"]) for s in steps[1:]]


def git(*args, cwd=ROOT, env=None):
    done = subprocess.run(["git", *args], cwd=cwd, capture_output=True, text=True,
                          env={**os.environ, **(env or {})})
    if done.returncode:
        stop(f"git {args[0]}: {done.stderr.strip()}")
    return done.stdout.strip()


def checkout(commit, folder):
    """What actions/checkout leaves: this commit alone, on main."""
    source = "file://" + git("rev-parse", "--path-format=absolute", "--git-common-dir")
    folder.mkdir()
    git("init", "-q", "-b", "main", cwd=folder)
    git("remote", "add", "origin", source, cwd=folder)
    git("fetch", "-q", "--no-tags", "--depth=1", "origin", f"+{commit}:refs/remotes/origin/main",
        cwd=folder, env={"GIT_CONFIG_COUNT": "1", "GIT_CONFIG_KEY_0": "uploadpack.allowAnySHA1InWant",
                         "GIT_CONFIG_VALUE_0": "true"})
    git("checkout", "-q", "--force", "-B", "main", "refs/remotes/origin/main", cwd=folder)


def main():
    if len(sys.argv) > 2 or sys.argv[1:2] in (["-h"], ["--help"]):
        sys.exit(__doc__)
    tool = shutil.which("podman") or shutil.which("docker")
    if not tool:
        stop("needs podman or docker")
    commit = git("rev-parse", "--verify", (sys.argv[1] if sys.argv[1:] else "HEAD") + "^{commit}")
    print("make ci:", git("log", "-1", "--format=%h %s", commit), flush=True)
    if not sys.argv[1:] and git("status", "--porcelain", "--untracked-files=no"):
        print("make ci: warning: your uncommitted changes aren't in it", flush=True)

    with tempfile.TemporaryDirectory(prefix="swan-ci-") as t:
        tmp = Path(t)
        shared, build = tmp / "ci", tmp / "build"
        (shared / "steps").mkdir(parents=True)
        build.mkdir()
        checkout(commit, shared / "checkout")
        # The steps of the commit, not of the files here.
        machine, steps = read_workflow((shared / "checkout" / WORKFLOW).read_text())
        for i, (name, script) in enumerate(steps):
            (shared / "steps" / f"{i:02}.sh").write_text(script + "\n")
            (shared / "steps" / f"{i:02}.name").write_text(name)
        (shared / "driver.sh").write_text(DRIVER)
        for path in [tmp, shared, *shared.rglob("*")]:
            path.chmod(path.stat().st_mode | (0o055 if path.is_dir() else 0o044))
        (build / "Containerfile").write_text(CONTAINERFILE.replace("@IMAGE@", IMAGES[machine]))
        (build / "sysctl").write_text(SYSCTL)
        (build / "sysctl").chmod(0o755)
        image = f"swan-ci-{machine}"
        made = subprocess.run([tool, "build", "--pull", "-q", "-t", image, "-f", build / "Containerfile", build],
                              capture_output=True, text=True)
        if made.returncode:
            stop(f"can't make the container:\n{made.stdout}{made.stderr}")
        home = "/home/runner"
        env = {"CI": "true", "GITHUB_ACTIONS": "true", "GITHUB_SHA": commit, "GITHUB_REF": "refs/heads/main",
               "GITHUB_REF_NAME": "main", "GITHUB_EVENT_NAME": "push", "GITHUB_WORKSPACE": f"{home}/work/swan/swan",
               "GITHUB_PATH": f"{home}/work/_temp/path", "GITHUB_ENV": f"{home}/work/_temp/env",
               "RUNNER_TEMP": f"{home}/work/_temp", "RUNNER_OS": "Linux", "LANG": "C.UTF-8",
               "DEBIAN_FRONTEND": "noninteractive"}
        # GitHub's is a whole machine, so none of a container's limits on system calls.
        done = subprocess.run([tool, "run", "--rm", "--init", "--security-opt", "seccomp=unconfined",
                               "-v", f"{shared}:/ci:ro", "-v", "swan-ci-apt:/var/cache/apt/archives",
                               "-v", f"swan-ci-pip:{home}/.cache/pip",
                               *(a for k, v in env.items() for a in ("-e", f"{k}={v}")),
                               image, "bash", "/ci/driver.sh"])
    print("\nmake ci:", "passed" if done.returncode == 0 else "FAILED")
    sys.exit(1 if done.returncode else 0)


main()
