"""meshoptimizer (Arseny Kapoulkine, MIT, ``LICENSE.md``), as the two WebAssembly modules of its npm package 1.3.0:
PyPI has it only as a source that wants a compiler. They import nothing, so they can reach nothing but their own memory, and
they give the same bits on every machine. To renew them: ``unpack(wasm)`` of ``meshopt_simplifier.js`` and
``meshopt_tangents.js``, written to a file."""

from __future__ import annotations

from functools import lru_cache
from pathlib import Path

import numpy as np

VERSION = "1.3.0"
LOCK_BORDER, ABSOLUTE, PRUNE, PERMISSIVE, REGULARIZE_LIGHT, FOLDS = 1, 4, 8, 32, 64, 128  # of simplify's options


@lru_cache
def _module(name: str):
    import wasmtime

    engine = wasmtime.Engine()
    return engine, wasmtime.Module(engine, (Path(__file__).parent / f"{name}.wasm").read_bytes())


def _call(name: str, function: str, arguments: list) -> tuple[object, list[np.ndarray]]:
    """An array goes in by its address and comes back as the call left it; a number goes as it is."""
    import wasmtime

    engine, module = _module(name)
    store = wasmtime.Store(engine)
    exports = wasmtime.Instance(store, module, []).exports(store)
    exports["__wasm_call_ctors"](store)
    memory, sbrk = exports["memory"], exports["sbrk"]
    told, places = [], []
    for a in arguments:
        if isinstance(a, np.ndarray):
            at = sbrk(store, (a.nbytes + 15) // 16 * 16) & 0xFFFFFFFF
            if at == 0xFFFFFFFF:
                raise MemoryError(f"{function} has no room for so many points")
            places.append((at, a))
            told.append(at - (1 << 32) if at >= 1 << 31 else at)
        else:
            told.append(a)
    for at, a in places:
        memory.write(store, a.tobytes(), at)
    result = exports[function](store, *told)
    return result, [np.frombuffer(memory.read(store, at, at + a.nbytes), a.dtype).reshape(a.shape) for at, a in places]


def thinned(points: np.ndarray, faces: np.ndarray, triangles: int, *, attributes: np.ndarray | None = None,
            options: int = 0, still: np.ndarray | None = None) -> tuple[np.ndarray, float]:
    """``faces`` brought down to ``triangles``, the edge that shows least first, over the vertices that are given; and by how
    much of a metre it strays. ``attributes`` are such that a difference of 1 weighs as a metre does. ``still``: the points
    that stay, whatever is asked."""
    p, f = np.ascontiguousarray(points, "<f4"), np.ascontiguousarray(faces, "<u4").ravel()
    a = np.zeros((len(p), 1), "<f4") if attributes is None else np.ascontiguousarray(attributes, "<f4")
    weights = np.full(a.shape[1], 0 if attributes is None else 1 / float(np.ptp(p, 0).max()), "<f4")
    count, back = _call("simplifier", "meshopt_simplifyWithAttributes", [
        np.zeros_like(f), f, len(f), p, len(p), 12, a, 4 * a.shape[1], weights, a.shape[1], np.zeros(len(p), "u1") if still is None else still.astype("u1"), 3 * triangles, 1e30,
        options | ABSOLUTE, np.zeros(1, "<f4")])
    return back[0][:count].reshape(-1, 3).astype(np.int64), float(back[-1][0])


def normals(points: np.ndarray, faces: np.ndarray, crease: float) -> np.ndarray:
    """A normal for each corner (m, 3, 3), smooth over every edge that turns by less than ``crease`` radians."""
    p, f = np.ascontiguousarray(points, "<f4"), np.ascontiguousarray(faces, "<u4").ravel()
    _, back = _call("tangents", "meshopt_generateNormals", [np.zeros((len(faces), 3, 3), "<f4"), f, len(f), p, len(p), 12, float(crease), 0.0])
    return back[0]


def tangents(points: np.ndarray, normal: np.ndarray, uv: np.ndarray, faces: np.ndarray) -> np.ndarray:
    """MikkTSpace's tangent for each corner (m, 3, 4), glTF's hand in the last. Its rule is told of a v that rises; a file's
    falls, so the hand is the other one."""
    p, n, t = (np.ascontiguousarray(a, "<f4") for a in (points, normal, uv))
    f = np.ascontiguousarray(faces, "<u4").ravel()
    _, back = _call("tangents", "meshopt_generateTangents", [np.zeros((len(faces), 3, 4), "<f4"), f, len(f), p, len(p), 12, n, 12, t, 8, 1])
    return back[0] * np.array([1, 1, 1, -1], "<f4")
