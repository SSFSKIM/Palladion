"""No code in the repository stops a process by a pattern on its name. Every machine, this Mac
included, is shared by many sessions at once, and a pattern reaches every session's processes
(CLAUDE.md, Traps): one test suite's clean-up ending the stand-in another suite's gate run was
about to reap is how this was learned. Lanes copy test helpers, so the rule is held here.

A process is stopped by its pid: the one a handle holds (Popen.kill, os.killpg on the group a
test started), or pids scoped by working directory to the caller's own directory, as
test_gate_hosts.py's daemons_in does."""

import ast
import os
import re
from pathlib import Path

from conftest import REPO

DIRS = ("tools", "python", "tests", "examples", "perf", "ci", "cpp", "rust")
SUFFIXES = {".py", ".sh", ".bash", ".toml"}
# the words are assembled, so this file holds none of what it forbids
P_KILL, KILL_ALL, P_GREP = "p" + "kill", "kill" + "all", "p" + "grep"
WORD = re.compile(rf"\b({P_KILL}|{KILL_ALL})\b")
# a kill fed by a name search on one line: kill $(pgrep ..), kill `pgrep ..`, pgrep .. | xargs kill,
# ps .. | grep .. | xargs kill
PIPED = re.compile(rf"kill\b[^\n]*(\$\(|`)\s*({P_GREP}|ps\b)"
                   rf"|({P_GREP}|\bps\b)[^\n]*\|\s*(xargs(\s+-\S+)*\s+)?(sudo\s+)?kill\b")
FIX = ("stop a process by its pid: the one its handle holds (Popen.kill, os.killpg of a group you "
       "started), or pids scoped by working directory to your own directory (as daemons_in in "
       "tools/tests/test_gate_hosts.py does); never by a pattern on a name, which reaches every "
       "session's processes on a shared machine (CLAUDE.md, Traps)")


# not ours, or not source: build outputs (a standalone cargo test's target/), vendored upstream code
SKIP_DIRS = {".venv", "node_modules", "__pycache__", "target", "build", "vendor", ".git"}


def sources(root: Path):
    for d in DIRS:
        for dp, dns, fns in os.walk(root / d):
            dns[:] = sorted(n for n in dns if n not in SKIP_DIRS)  # pruned, never entered
            for n in sorted(fns):
                yield from candidate(Path(dp) / n)


def candidate(p: Path):
    """`p` if it is code: a source suffix, or a script with a shebang."""
    if p.suffix in SUFFIXES:
        yield p
    elif not p.suffix and p.is_file():
        try:
            with p.open("rb") as f:
                if f.read(2) == b"#!":
                    yield p
        except OSError:
            pass


def python_hits(text: str) -> list[tuple[int, str]]:
    """A function that searches for processes by name and signals pids with os.kill/os.killpg, with
    no scoping by working directory: no read of a /proc/<pid>/cwd link in it (a `cwd=` given to the
    search itself scopes nothing). A Popen ended through its handle is not a search's pid."""
    try:
        tree = ast.parse(text)
    except SyntaxError:
        return []
    hits = []
    for fn in ast.walk(tree):
        if not isinstance(fn, (ast.FunctionDef, ast.AsyncFunctionDef)):
            continue
        consts = [n.value for n in ast.walk(fn) if isinstance(n, ast.Constant) and isinstance(n.value, str)]
        searches = any(c == P_GREP or c.startswith(P_GREP + " ") for c in consts)
        signals = any(isinstance(n, ast.Call) and isinstance(n.func, ast.Attribute)
                      and n.func.attr in ("kill", "killpg") and isinstance(n.func.value, ast.Name)
                      and n.func.value.id == "os" for n in ast.walk(fn))
        if searches and signals and not any("/cwd" in c for c in consts):
            hits.append((fn.lineno, f"{fn.name}() signals what {P_GREP} found by name"))
    return hits


def hits_in(path: Path) -> list[str]:
    text = path.read_text(errors="replace")
    out = []
    for i, line in enumerate(text.splitlines(), 1):
        if line.lstrip().startswith("#"):
            continue
        if WORD.search(line) or PIPED.search(line):
            out.append(f"{path}:{i}: {line.strip()}")
    if path.suffix == ".py" or text.startswith("#!/usr/bin/env python"):
        out += [f"{path}:{n}: {why}" for n, why in python_hits(text)]
    return out


def test_no_code_stops_a_process_by_a_pattern_on_its_name():
    found = [h for p in sources(REPO) for h in hits_in(p)]
    assert not found, "\n".join(found) + "\n\n" + FIX


def test_the_check_finds_each_form_it_forbids(tmp_path):
    planted = {
        "a.py": f'import subprocess\nsubprocess.run(["{P_KILL}", "-f", "standin"])\n',
        "a2.py": f'import subprocess\nsubprocess.run("{P_KILL} -f standin", shell=True)\n',  # a shell string
        "b.sh": f"#!/bin/sh\n{KILL_ALL} sleep\n",
        "c.sh": f"#!/bin/sh\nkill $({P_GREP} -f standin)\n",
        "d.sh": f"#!/bin/sh\n{P_GREP} -f standin | xargs kill -9\n",
        "f.sh": f"#!/bin/sh\n{P_GREP} -f standin | xargs -r kill\n",
        "g.sh": "#!/bin/sh\nps ax | grep standin | awk '{print $1}' | xargs -r -n1 kill -9\n",
        "h.py": ("import os, subprocess\n"  # a cwd= on the search scopes nothing
                 "def end(path):\n"
                 f'    for p in subprocess.run(["{P_GREP}", "-f", "s"], cwd=path, capture_output=True, text=True).stdout.split():\n'
                 "        os.kill(int(p), 9)\n"),
        "e.py": ("import os, subprocess\n"
                 "def end():\n"
                 f'    for p in subprocess.run(["{P_GREP}", "-f", "standin"], capture_output=True, text=True).stdout.split():\n'
                 "        os.kill(int(p), 9)\n"),
    }
    for name, text in planted.items():
        (tmp_path / name).write_text(text)
        assert hits_in(tmp_path / name), name
    scoped = ("import os, subprocess\n"
              "def end(path):\n"
              f'    ps = subprocess.run(["{P_GREP}", "-f", "standin"], capture_output=True, text=True).stdout.split()\n'
              '    for p in [p for p in ps if os.path.realpath(f"/proc/{p}/cwd").startswith(path)]:\n'
              "        os.kill(int(p), 9)\n"
              "# a comment may name the forbidden word: " + P_KILL + "\n")
    (tmp_path / "ok.py").write_text(scoped)
    assert hits_in(tmp_path / "ok.py") == []
    handle = ("import subprocess\n"  # a read-only search beside a child ended through its handle
              "def check(child):\n"
              f'    subprocess.run(["{P_GREP}", "-f", "s"])\n'
              "    child.kill()\n")
    (tmp_path / "ok2.py").write_text(handle)
    assert hits_in(tmp_path / "ok2.py") == []
