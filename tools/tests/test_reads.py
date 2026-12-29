"""ci/areas.toml's [reads] says which jobs read a path, and a run at a new head takes over the passes of all others. So a job
that comes to a file by what it runs, imports or names is one that the file's line names. What no such reading shows (a test
that walks the repository) is the line's own to say."""

import ast
import re
import subprocess
import sys
import tomllib
from pathlib import Path, PurePosixPath

import pytest
from conftest import REPO

sys.path.insert(0, str(REPO / "tools/lib"))
import areas  # noqa: E402

ROOTS = {"palladion": "python", "palladion_materializer": "python/palladion_materializer/src"}
UNIT_DIRS = ("python/palladion/", "tools/tests/")  # pytest.ini testpaths


def tracked() -> list[str]:
    r = subprocess.run(["git", "ls-files", "-z"], cwd=REPO, capture_output=True, text=True)
    if r.returncode:
        pytest.skip("not a git checkout")
    return [p for p in r.stdout.split("\0") if p]


def is_test(p: str) -> bool:
    return PurePosixPath(p).name.startswith("test_") and p.endswith(".py") or PurePosixPath(p).name == "conftest.py"


class Files:
    def __init__(self):
        self.all = tracked()
        self.set = set(self.all)
        self.python = [p for p in self.all if p.endswith(".py") and not p.startswith("docs/")]
        self.by_stem: dict[str, list[str]] = {}
        for p in self.python:
            self.by_stem.setdefault(PurePosixPath(p).stem, []).append(p)
        self.next: dict[str, set[str]] = {}

    def text(self, p: str) -> str:
        return (REPO / p).read_text(errors="replace")

    def named(self, text: str, at: PurePosixPath) -> set[str]:
        """The files that a text names, from the root or from the directory `at`."""
        found = re.findall(r"[\w./-]+\.(?:py|sh)\b", text)
        return {p for x in found for p in (x.lstrip("/"), str(at / x)) if p in self.set}

    def of(self, p: str) -> set[str]:
        """The files that `p` imports, runs or names."""
        if p not in self.next:
            self.next[p] = (self.of_python(p) if p.endswith(".py") else self.named(uncommented(self.text(p)), PurePosixPath(p).parent)) - {p}
        return self.next[p]

    def of_python(self, p: str) -> set[str]:
        at, out = PurePosixPath(p).parent, set()
        try:
            trees = [ast.parse(self.text(p))]
        except SyntaxError:
            return out
        said = {id(n.body[0].value) for n in ast.walk(trees[0]) if isinstance(n, (ast.Module, ast.FunctionDef, ast.ClassDef, ast.AsyncFunctionDef))
                and n.body and isinstance(n.body[0], ast.Expr)}  # docstrings
        inner = {id(n.left) for n in ast.walk(trees[0]) if isinstance(n, ast.BinOp)}  # of a longer path
        for n in list(ast.walk(trees[0])):
            if isinstance(n, ast.Constant) and isinstance(n.value, str) and id(n) not in said:
                out |= self.named(n.value, at) | self.document(n.value)
                if "import " in n.value and "\n" in n.value:  # a scene or a program written out by a check
                    try:
                        trees.append(ast.parse(n.value))
                    except SyntaxError:
                        pass
            elif isinstance(n, ast.BinOp) and id(n) not in inner and (path := joined(n)):
                out |= {path} & self.set | self.document(path)
        for t in trees:
            for n in ast.walk(t):
                if isinstance(n, ast.Import):
                    for a in n.names:
                        out |= self.module(a.name, (), 0, at)
                elif isinstance(n, ast.ImportFrom):
                    out |= self.module(n.module or "", [a.name for a in n.names], n.level, at)
        return out

    def document(self, path: str) -> set[str]:
        """The document that a string is the path of, or what lies in that directory of documents."""
        if not path.startswith("docs/") or len(path) == len("docs/"):
            return set()
        return {q for q in self.all if areas.under(q, path) or areas.under(q, path.rstrip("/") + "/")}

    def module(self, name: str, names, level: int, at: PurePosixPath) -> set[str]:
        parts = name.split(".") if name else []
        if level:
            for _ in range(level - 1):
                at = at.parent
            q = at.joinpath(*parts)
        elif parts[0] in ROOTS:
            q = PurePosixPath(ROOTS[parts[0]]).joinpath(*parts)
        elif len(parts) > 1:
            q = PurePosixPath(*parts)  # from the root, as perf.c11.x
        else:  # a script's own neighbour, or one it put on its path
            found = self.by_stem.get(parts[0], [])
            return {x for x in found if PurePosixPath(x).parent == at} or set(found)
        return {str(x) for x in (q.with_suffix(".py") if parts else q / "__init__.py", q / "__init__.py", *(q / f"{n}.py" for n in names))} & self.set

    def closure(self, roots: set[str]) -> set[str]:
        seen, todo = set(), list(roots)
        while todo:
            p = todo.pop()
            if p not in seen:
                seen.add(p)
                if p.endswith((".py", ".sh")) and not p.startswith("docs/"):
                    todo += self.of(p)
        return seen


def uncommented(text: str) -> str:
    return re.sub(r"(?m)(^|\s)#.*$", "", text)


def joined(n: ast.AST) -> str:
    """`X / "docs" / "a"` as `docs/a`."""
    parts = []
    while isinstance(n, ast.BinOp) and isinstance(n.op, ast.Div) and isinstance(n.right, ast.Constant) and isinstance(n.right.value, str):
        parts.insert(0, n.right.value)
        n = n.left
    return "/".join(parts)


@pytest.fixture(scope="module")
def jobs() -> dict[str, set[str]]:
    """Every file that each of premerge's jobs comes to: any other runs at every head."""
    files = Files()
    roots: dict[str, set[str]] = {}
    for f in sorted((REPO / "ci/jobs.d").glob("*.toml")):
        for j in tomllib.loads(f.read_text())["job"]:
            if "premerge" not in j.get("groups", []):
                continue
            run = j["run"]
            at = PurePosixPath(m[1]) if (m := re.search(r"\bcd ([\w./-]+) &&", run)) else PurePosixPath(".")
            mine = roots.setdefault(j["name"], set())
            mine |= files.named(uncommented(run), at)
            if "pytest" in run:
                dirs = [x.rstrip("/") + "/" for x in re.findall(r"[\w./-]+", run) if (REPO / x).is_dir()] + ([f"{at}/tests/"] if m else [])
                mine |= {p for p in files.python if is_test(p) and any(p.startswith(d) for d in dirs if d != "./")}
    tests = {p for p in files.python if is_test(p) and p.startswith(UNIT_DIRS)}
    ctest: set[str] = set()
    for c in (p for p in files.all if p.endswith("CMakeLists.txt") and not p.startswith("docs/")):
        text, at = uncommented(files.text(c)).replace("${CMAKE_CURRENT_SOURCE_DIR}/", ""), PurePosixPath(c).parent
        ctest |= files.named(text, at) | {p for p in files.all if p.startswith("docs/") and p in text}
        for m in re.finditer(r"pytest([^)]*)\)", text):
            dirs = [str(at / x) + "/" for x in re.findall(r"[\w./-]+", m[1]) if (REPO / at / x).is_dir()]
            ctest |= {p for p in files.python if is_test(p) and any(p.startswith(d) for d in dirs)}
    roots["unit"] |= tests | ctest
    roots["unit-sanitize"] |= ctest
    return {j: files.closure(r) for j, r in roots.items()}


def test_every_job_that_comes_to_a_file_is_on_the_file_s_line(jobs):
    cfg = areas.load(REPO)
    missing = []
    for p in tracked():
        by = areas.readers(cfg, p)
        if by is None:
            continue
        # a document's tests give the same on every machine, so `unit@linux` is enough there
        by |= {x.split("@")[0] for x in by} if areas.is_document(p) else set()
        missing += [f"{p}: {j}" for j, of in jobs.items() if p in of and j not in by]
    assert not missing, "ci/areas.toml [reads] leaves out, by line: " + "; ".join(missing[:20])


def test_the_lines_name_jobs_and_files_there_are_and_a_machine_that_reads_all_code():
    import gate
    cfg, reads = gate.load_config(REPO), areas.load(REPO)["reads"]
    files = tracked()
    for pattern, by in reads.items():
        assert any(areas.matches(pattern, p) for p in files), f"{pattern}: no such file"
        for x in by:
            job, _, role = x.partition("@")
            assert any("premerge" in e.groups for e in cfg.jobs[job]) and (not role or role in cfg.job_hosts(job)), f"{pattern}: {x}"
        assert pattern.startswith("docs/") or {"unit", "unit@linux"} & set(by), f"{pattern}: tests of tools/tests read all code"


@pytest.mark.parametrize("path, by", [
    ("python/palladion/ir/tests/test_wire_writers.py", {"unit"}),
    ("python/palladion/tests/test_field.py", {"unit"}),
    ("python/palladion/timeline/tests/lens_audit/record.py", {"unit"}),
    ("python/palladion/tex/tests/measured_structures.json", None),  # a C++ suite's Python reads it too
    ("python/palladion/core/scene.py", None),
    ("python/palladion_materializer/tests/test_none.py", {"materializer", "materializer-engine", "unit@linux"}),
    ("python/palladion_materializer/tests/entries.py", None),
    ("tests/reference/scene/world.cpp", {"unit", "unit-sanitize"}), ("tests/reference/paint/CMakeLists.txt", {"unit", "unit-sanitize"}),
    ("tests/reference/CMakeLists.txt", None), ("tools/lib/gate.py", None), ("ci/areas.toml", None), ("shaders/a.slang", None), ("cpp/CLAUDE.md", None),
    ("docs/doperpowers/specs/none.md", set()), ("CLAUDE.md", set()), (".doperpowers/repo-facts.md", set()),
    ("docs/authoring.md", {"unit@linux"}),
])
def test_what_the_lines_say_of_a_path(path, by):
    assert areas.readers(areas.load(REPO), path) == by


@pytest.mark.parametrize("pattern, path, does", [
    ("a/**/t/**.py", "a/t/x.py", True), ("a/**/t/**.py", "a/b/c/t/d/x.py", True), ("a/**/t/**.py", "a/b/tt/x.py", False),
    ("a/**/t/**.py", "a/t/x.pyc", False), ("a/*.py", "a/b.py", True), ("a/*.py", "a/b/c.py", False), ("a.b", "axb", False),
    ("a/", "a/b/c", True), ("a/", "ab", False), ("a/b", "a/b/c", False),
])
def test_a_line_s_pattern(pattern, path, does):
    assert areas.matches(pattern, path) is does
