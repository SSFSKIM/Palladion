"""What a film has in numbers, in a few that hold on every machine: the last digit of a sine is another on another processor, so a digest of them all is, too."""

from __future__ import annotations

import json
import subprocess
from typing import Iterable, Iterator

import numpy as np

from .evaluation import build, frames_by_id

#: How near to what they were such sums are, on any machine.
NEAR = 2e-5


def sums(numbers: Iterable) -> tuple[int, tuple[float, ...]]:
    """How many numbers there are, and six sums of them all, in each of which every number is added or taken away as a coin falls: one that is
    another by .001 moves each sum by as much, and two hardly undo each other in all six."""
    all_of = [np.asarray(v, float).ravel() for v in numbers]
    v = np.nan_to_num(np.concatenate([np.empty(0), *all_of]), nan=2.0, posinf=3.0, neginf=-3.0)
    coins = np.random.RandomState(0)  # whose numbers stay the same from one numpy to the next
    return len(v), tuple(round(float(np.sum(np.where(coins.randint(0, 2, len(v)), v, -v))), 6) for _ in range(6))


def evaluated(wire: bytes, pld_ir: str, tmp) -> Iterator[np.ndarray]:
    """All numbers of what the engine evaluates at every frame. What it names by a digest of its bytes has none, nor has a property that is as
    where nobody says it: so one that the engine learns to know later changes no film that doesn't use it."""
    package = build(wire, tmp, pld_ir)
    properties = subprocess.check_output([pld_ir, "properties"]).splitlines()
    unset = {p["name"]: [float(v) for v in p["unset"]] for p in map(json.loads, properties)}
    for nodes in frames_by_id(package, pld_ir):
        yield np.fromiter(_numbers(nodes, unset), float)


def _numbers(nodes: dict, unset: dict) -> Iterator[float]:
    todo = [nodes]
    while todo:
        it = todo.pop()
        if isinstance(it, dict):
            todo += [v for k, v in reversed(it.items()) if k not in ("kind", "resource", "verbs") and not (k in unset and _alike(_read(v), unset[k]))]
        elif isinstance(it, list):
            todo += reversed(it)
        else:
            yield _number(it)


def _number(v) -> float:
    return float.fromhex(v) if isinstance(v, str) else float(v)


def _alike(a: list | None, b: list) -> bool:
    """But for the last digits: a turn that comes out as 0 on one processor is 1e-17 on another, and would count there."""
    return a is not None and len(a) == len(b) and all(x == y or abs(x - y) < 1e-9 for x, y in zip(a, b))


def _read(v) -> list | None:
    return [_number(x) for x in v] if isinstance(v, list) and not any(isinstance(x, (list, dict)) for x in v) else None
