"""Every warning class the SDK defines, rebuilt from its args (`type(w)(*w.args)`, as
pytest-xdist carries a worker's warning to the controller) and through pickle, prints as it
did and names its code once. A coded warning that puts its code into its args (the old
`super().__init__(f"{CODE}: {message}")`) prints "CODE: CODE: ..." when rebuilt, and one of
several arguments cannot be rebuilt at all: keep the constructor's arguments as the args and
add the code in `__str__`.

The classes are found from the source (every class, outside tests, whose bases name a
warning class, transitively), so a new one is held to this without being listed here."""

import ast
import builtins
import importlib
import inspect
import pickle
from pathlib import Path

import pytest

import palladion

ROOT = Path(palladion.__file__).parent


def _warning_classes() -> list[tuple[str, str]]:
    """(module, class name) of every class outside tests whose bases name a warning class."""
    defs = []
    for path in sorted(ROOT.rglob("*.py")):
        if "tests" in path.relative_to(ROOT).parts:
            continue
        module = ".".join(("palladion", *path.relative_to(ROOT).with_suffix("").parts))
        module = module.removesuffix(".__init__")
        for node in ast.walk(ast.parse(path.read_text(encoding="utf-8"))):
            if isinstance(node, ast.ClassDef):
                bases = {b.id if isinstance(b, ast.Name) else b.attr for b in node.bases
                         if isinstance(b, (ast.Name, ast.Attribute))}
                defs.append((module, node.name, bases))
    names = {n for n in dir(builtins) if n.endswith("Warning")} | {"Warning"}
    grew = True
    while grew:  # a class whose base is a warning class defined here is one too
        before = len(names)
        names |= {name for _m, name, bases in defs if bases & names}
        grew = len(names) > before
    return sorted({(m, name) for m, name, bases in defs if bases & names})


CLASSES = _warning_classes()


def _made(cls):
    """`cls` made with a distinct placeholder for each required argument."""
    params = [p for p in list(inspect.signature(cls.__init__).parameters.values())[1:]
              if p.default is p.empty and p.kind in (p.POSITIONAL_ONLY, p.POSITIONAL_OR_KEYWORD)]
    return cls(*(f"placeholder {i} of {cls.__name__}" for i in range(len(params))))


def test_the_scan_finds_the_sdk_warnings():
    found = {name for _m, name in CLASSES}
    assert {"FrameClockWarning", "ScriptDroppedWarning", "BaseEditWarning", "PlainReadWarning",
            "GenerationWarning", "PlayComposedWarning", "SurfaceKeywordWarning"} <= found


@pytest.mark.parametrize("module,name", CLASSES, ids=[n for _m, n in CLASSES])
def test_a_warning_rebuilt_from_its_args_or_pickled_prints_as_it_did_and_names_its_code_once(module, name):
    cls = getattr(importlib.import_module(module), name)
    assert issubclass(cls, Warning)
    w = _made(cls)
    for again in (type(w)(*w.args), pickle.loads(pickle.dumps(w))):
        assert type(again) is cls and str(again) == str(w)
        assert vars(again) == vars(w)
    code = getattr(w, "code", None)
    if isinstance(code, str) and code:
        assert str(w).count(code) == 1, str(w)
