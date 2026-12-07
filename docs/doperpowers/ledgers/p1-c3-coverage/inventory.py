#!/usr/bin/env python3
"""Enumerate the on-screen vocabulary of the pinned Manim CE release into inventory.json.

Run with an interpreter that has exactly manim==0.20.1 installed (nothing here is
Palladion code, and nothing of Manim's is copied but names, signatures' defaults and
line references):

    <venv>/bin/python -I inventory.py            # writes inventory.json beside this file

What it lists (C3's acceptance, "Manim CE coverage"): every public class defined in
the `manim` package that is a Mobject or an Animation, every public rate function,
every camera class with its public methods, and every Scene class with the public
methods that change what is on screen. "Public" is: defined in a module of the
package, its name without a leading underscore. Whether a name is exported from the
top-level `manim` namespace is recorded, not used as a filter, so vocabulary reachable
only by its module path is listed too.
"""
from __future__ import annotations

import hashlib
import importlib
import importlib.metadata as md
import inspect
import json
import pkgutil
import sys
import warnings
from pathlib import Path

warnings.simplefilter("ignore")
sys.dont_write_bytecode = True

import manim  # noqa: E402

PIN = "0.20.1"
assert manim.__version__ == PIN, f"this inventory is of manim=={PIN}, found {manim.__version__}"

from manim import Animation, Mobject, Scene  # noqa: E402
from manim.camera.camera import Camera  # noqa: E402
from manim.mobject.opengl.opengl_mobject import OpenGLMobject  # noqa: E402
import manim.utils.rate_functions as rf  # noqa: E402

ROOT = Path(manim.__file__).resolve().parent


def record_digest() -> str:
    """SHA-256 of the installed wheel's RECORD, after checking every .py file of the
    package against the hash RECORD gives it, so the inventory is of the release's
    bytes and not of a locally edited copy."""
    dist = md.distribution("manim")
    record = dist.read_text("RECORD")
    import base64
    for line in record.splitlines():
        path, algo_hash, _size = line.rsplit(",", 2)
        if not path.startswith("manim/") or not path.endswith(".py") or not algo_hash:
            continue
        algo, want = algo_hash.split("=", 1)
        got = base64.urlsafe_b64encode(hashlib.new(algo, (ROOT.parent / path).read_bytes()).digest()).rstrip(b"=")
        assert got.decode() == want, f"{path} differs from the released wheel"
    return hashlib.sha256(record.encode()).hexdigest()


def modules():
    """Every module of the package that imports here; the ones that do not are returned
    by name with the error, so a silent gap cannot hide vocabulary."""
    mods, failed = {}, {}
    for info in pkgutil.walk_packages(manim.__path__, "manim."):
        if ".__main__" in info.name or info.name.startswith("manim.cli") or ".templates" in info.name:
            continue
        try:
            mods[info.name] = importlib.import_module(info.name)
        except Exception as e:  # noqa: BLE001
            failed[info.name] = f"{type(e).__name__}: {e}"
    return mods, failed


TOP = {n for n in dir(manim) if not n.startswith("_")}


def where(obj) -> tuple[str, int]:
    try:
        f = Path(inspect.getsourcefile(obj)).resolve().relative_to(ROOT.parent).as_posix()
        return f, inspect.getsourcelines(obj)[1]
    except Exception:  # noqa: BLE001
        return "", 0


def default_of(cls, name: str):
    """The default of constructor parameter `name`, from the nearest class in the MRO
    whose own __init__ declares it."""
    for k in cls.__mro__:
        init = k.__dict__.get("__init__")
        if init is None:
            continue
        try:
            p = inspect.signature(init).parameters.get(name)
        except (TypeError, ValueError):
            continue
        if p is not None and p.default is not inspect.Parameter.empty:
            d = p.default
            return getattr(d, "__name__", None) or repr(d)
    return None


def init_params(cls) -> list[str]:
    init = cls.__dict__.get("__init__")
    if init is None:
        return []
    try:
        return [n for n, p in inspect.signature(init).parameters.items()
                if n != "self" and p.kind not in (p.VAR_POSITIONAL, p.VAR_KEYWORD)]
    except (TypeError, ValueError):
        return []


def own_methods(cls) -> list[dict]:
    out = []
    for name, member in cls.__dict__.items():
        if name.startswith("_"):
            continue
        fn = member.__func__ if isinstance(member, (staticmethod, classmethod)) else member
        if isinstance(member, property):
            kind, fn = "property", member.fget
        elif inspect.isfunction(fn):
            kind = "method"
        else:
            continue
        f, line = where(fn)
        out.append({"name": name, "kind": kind, "line": line})
    return sorted(out, key=lambda m: m["name"])


def main() -> None:
    mods, failed = modules()
    classes: dict[str, dict] = {}
    for mname, mod in sorted(mods.items()):
        for name, cls in vars(mod).items():
            if not inspect.isclass(cls) or cls.__module__ != mname or name.startswith("_"):
                continue
            if issubclass(cls, Animation):
                cat = "animation"
            elif issubclass(cls, Camera) or mname.startswith("manim.camera") or name == "OpenGLCamera":
                cat = "camera"  # OpenGLCamera is an OpenGLMobject by inheritance and a camera by role
            elif issubclass(cls, (Mobject, OpenGLMobject)):
                cat = "mobject"
            elif issubclass(cls, Scene):
                cat = "scene"
            else:
                continue
            f, line = where(cls)
            e = {
                "name": name, "module": mname, "category": cat, "file": f, "line": line,
                "top_level": name in TOP and getattr(manim, name, None) is cls,
                "bases": [b.__name__ for b in cls.__bases__ if b is not object],
                "opengl": issubclass(cls, OpenGLMobject) or ".opengl" in mname,
                "params": init_params(cls),
            }
            if cat == "animation":
                e["rate_func"] = default_of(cls, "rate_func") or "smooth"
                e["run_time"] = default_of(cls, "run_time")
                e["lag_ratio"] = default_of(cls, "lag_ratio")
            if cat in ("camera", "scene"):
                e["methods"] = own_methods(cls)
            key = f"{mname}.{name}"
            classes[key] = e
    rates = []
    for name, fn in inspect.getmembers(rf, inspect.isfunction):
        if fn.__module__ != rf.__name__ or name.startswith("_"):
            continue
        f, line = where(inspect.unwrap(fn))
        rates.append({"name": name, "line": line, "top_level": name in TOP,
                      "params": [p for p in inspect.signature(fn).parameters]})
    out = {
        "manim_version": PIN,
        "wheel_record_sha256": record_digest(),
        "modules_imported": len(mods),
        "modules_failed": failed,
        "classes": [classes[k] for k in sorted(classes)],
        "rate_functions": sorted(rates, key=lambda r: r["name"]),
    }
    path = Path(__file__).resolve().parent / "inventory.json"
    path.write_text(json.dumps(out, indent=1, sort_keys=True) + "\n")
    from collections import Counter
    print(Counter(c["category"] for c in out["classes"]), len(rates), "rate functions;", "failed:", failed)


if __name__ == "__main__":
    main()
