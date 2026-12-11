"""The closure reads of the shape vocabulary, recorded on trunk and compared on a head
(C3 AD4: the SDK states no Close; every closure read answers as trunk's own predicate
answers it).

Each case builds a shape; each of its paths is read by every read that once could lean on
a Close: `is_closed`, `get_subpaths`, `close_path`, `make_smooth`'s output, an append of a
line from the path's first point, and a dashed shape's dash count. Expressions are
evaluated at `VALUES` (every time, runtime-input, read and loop leaf bound to the value);
point arrays are kept as the SHA-256 of their float64 values in hex. A read that raises is
recorded by its exception type.

Record trunk's answers from a trunk checkout, so its `palladion` is the one imported (as a
module, `-m`: started on the file, Python would take it for a scene script):

    cd <trunk worktree> && tools/env sh -c 'cd <this directory> && python3 -m closure_reads \
        --trunk <sha> --out <fixture>'

on each platform the suite runs on (the fixture is named for it), and commit the fixtures
beside this file; `test_closure_reads.py` reads the head against its platform's. A record
names the float environment it was made in (`float_env`) and its recorder (`recorder_id`):
digest reads are compared only in that environment, and on the recorder they must be.
"""

from __future__ import annotations

import argparse
import ctypes
import hashlib
import json
import math
import platform
import subprocess
import sys
from pathlib import Path

import numpy as np

import palladion.geometry as G
from palladion import expr as X
from palladion import timeline as TL
from palladion.core import Dash
from palladion.ir.schema_fb import ExprOp as Op
from palladion.mobject import ValueTracker, VMobject, point
from palladion.theme import ORIGIN, RIGHT, UP, UR

TAU = math.tau
VALUES = (0.7, 1.0, 2.5)
# One record per platform: libm's last bits differ between them, and the reads are exact.
PLATFORM = f"{sys.platform}-{platform.machine()}"
FIXTURE = Path(__file__).with_name(f"closure_reads.{PLATFORM}.json")

# Reads whose answer is a digest of exact float64 values (`_digest`): the last bits of libm,
# numpy's CPU-dispatched loops and BLAS's kernels reach them, so they are compared only in the
# float environment that recorded them. Every other read is structural and compared anywhere.
DIGESTS = ("points", "make_smooth")


def _blas() -> str | None:
    """numpy's BLAS, and on Linux the OpenBLAS kernel it dispatched to on this CPU."""
    name = np.__config__.CONFIG["Build Dependencies"]["blas"].get("name")
    if not sys.platform.startswith("linux"):
        return name
    try:
        path = next(line.split()[-1] for line in open("/proc/self/maps") if "openblas" in line)
        lib = ctypes.CDLL(path)
    except (OSError, StopIteration):
        return name
    for symbol in ("scipy_openblas_get_corename64_", "scipy_openblas_get_corename", "openblas_get_corename64_",
                   "openblas_get_corename"):
        get = getattr(lib, symbol, None)
        if get is not None:
            get.restype = ctypes.c_char_p
            return f"{name}:{get().decode()}"
    return name


def _libc() -> str | None:
    """The C library whose libm the reads call: glibc's version, or macOS's (its libm is the system's)."""
    if sys.platform == "darwin":
        return f"macOS-{platform.mac_ver()[0]}"
    name, version = platform.libc_ver()
    return f"{name}-{version}" if name else None


def float_env() -> dict:
    """What decides the last bits of this machine's float64 arithmetic as far as it can be read:
    the platform, Python and numpy, the C library (macOS's version on a Mac), the CPU features numpy enabled (its
    dispatched loops, and a proxy for libm's own dispatch) and the BLAS kernel. It does not
    distinguish two CPUs with the same features whose instructions round differently, a libm
    of the same version built differently, or a BLAS that picks kernels by more than the name
    it reports (Accelerate reports none)."""
    from numpy._core import _multiarray_umath as umath

    return {"platform": PLATFORM, "python": platform.python_version(), "numpy": np.__version__,
            "libc": _libc(), "blas": _blas(),
            "cpu_features": sorted(k for k, v in umath.__cpu_features__.items() if v)}


def recorder_id() -> str | None:
    """This machine's id as a record names its recorder: a hash of the operating system's
    random machine id (/etc/machine-id, or the platform UUID on macOS), never a name."""
    try:
        if sys.platform == "darwin":
            out = subprocess.run(["ioreg", "-rd1", "-c", "IOPlatformExpertDevice"], capture_output=True,
                                 text=True, check=True).stdout
            raw = next(line.split('"')[-2] for line in out.splitlines() if "IOPlatformUUID" in line)
        else:
            raw = Path("/etc/machine-id").read_text().strip()
    except (OSError, subprocess.SubprocessError, StopIteration, IndexError):
        return None
    return hashlib.sha256(f"palladion closure reads {raw}".encode()).hexdigest()[:16] if raw else None


_SCENE = TL.Scene()
R = _SCENE.core.runtime_input("closure_reads_r", 1.0, min=0.5, max=3.0)


class _At(X._Eval):
    def __init__(self, v: float):
        super().__init__()
        self.v = v

    def value(self, e, frame):
        if e.op in (Op.Read, Op.RuntimeInput, Op.Time, Op.Param):
            return np.float64(self.v)
        return super().value(e, frame)


def _numbers(a, v: float) -> list[str]:
    out = []
    for c in np.asarray(a, dtype=object).reshape(-1):
        c = c.value if isinstance(c, X.Expr) and c.op == Op.Const else c
        out.append(float(_At(v).value(c, None) if isinstance(c, X.Expr) else c).hex())
    return out


def _digest(a) -> list[str]:
    """The SHA-256 of the points evaluated at each of VALUES."""
    return [hashlib.sha256(" ".join(_numbers(a, v)).encode()).hexdigest()[:24] for v in VALUES]


def _guard(read):
    try:
        return read()
    except Exception as e:  # noqa: BLE001 - a read that raises is an answer
        return f"raise:{type(e).__name__}"


def _paths(m) -> list:
    return [p for p in m.get_family() if isinstance(p, VMobject) and len(p._pts)]


def reads(p) -> dict:
    """Every closure read of one path, each on its own copy."""

    def close():
        c = p.copy()
        c.close_path()
        return [len(c.points), _digest(c.points)]

    def append():
        q = p.copy()
        other = VMobject(expression_points=p.expression_points).start_new_path(q.points[0]).add_line_to((3, 3, 0))
        q.append_vectorized_mobject(other)
        return [len(s) for s in q.get_subpaths()]

    out = {
        "points": _guard(lambda: _digest(p.points)),
        "is_closed": _guard(lambda: bool(p.is_closed())),
        "subpaths": _guard(lambda: [len(s) for s in p.get_subpaths()]),
        "close_path": _guard(close),
        "make_smooth": _guard(lambda: _digest(p.copy().make_smooth().points)),
        "append": _guard(append),
    }
    if hasattr(p, "get_dash_pieces"):
        out["dashes"] = _guard(lambda: len(p.get_dash_pieces()))
    return out


# -- the shapes -------------------------------------------------------------------------------

def _cubic(p, a, h1, h2, b):
    return p.start_new_path(a).add_cubic_bezier_curve_to(h1, h2, b)


def _expr():
    return VMobject(expression_points=True)


def _seam(mk, gap):
    p = mk()
    _cubic(p, (0, 1, 0), (0, 2, 0), (1, 1, 0), (1, 0, 0))
    return _cubic(p, (1, gap, 0), (2, 1, 0), (1, 2, 0), (gap, 1, 0))


def _node_scale(p, s):
    p.node.scale = (s, s, 1.0)
    return p


def _chord_counted(line):
    line.node.dash = Dash(dash_length=1e-7)
    return line


def _radii():
    """Constant radii and the two that vary (a runtime input, a tracker's value)."""
    return [("1e-3", 1e-3), ("1", 1.0), ("1e3", 1e3), ("1e6", 1e6), ("R", R), ("tracker", None)]


def _r(r):
    return ValueTracker(1.0).value if r is None else r


def cases() -> dict:
    """Name -> a function building the shape (fresh on each call)."""
    out = {}
    from palladion.geometry.tests.test_expression_paths import BUILDS, V  # V4's vocabulary
    for name, build in sorted(BUILDS.items()):
        out[f"v4 {name} (expression)"] = lambda build=build: build(V)
        out[f"v4 {name} (1.3)"] = lambda build=build: build(1.3)
    for rn, r in _radii():
        out[f"circle r={rn}"] = lambda r=r: G.Circle(radius=_r(r))
        out[f"annulus r={rn}"] = lambda r=r: G.Annulus(inner_radius=0.5 * _r(r), outer_radius=_r(r))
        out[f"dashed circle r={rn}"] = lambda r=r: G.DashedVMobject(G.Circle(radius=_r(r)))
        for start in (0.0, 0.3, 2.0, -2.0, 3.0, 1e5):
            out[f"arc whole start={start} r={rn}"] = lambda r=r, start=start: G.Arc(
                radius=_r(r), start_angle=start, angle=TAU)
            out[f"arc 1.0 start={start} r={rn}"] = lambda r=r, start=start: G.Arc(
                radius=_r(r), start_angle=start, angle=1.0)
    out["arc whole start=V"] = lambda: G.Arc(start_angle=R, angle=TAU)
    out["dashed line near"] = lambda: G.DashedLine((0, 0, 0), (8e-7, 0, 0), dash_length=1e-7)
    out["dashed line"] = lambda: G.DashedLine((0, 0, 0), (3, 1, 0), dash_length=0.5)
    # counted from the chord at each instant (the engine's rule), ends 8e-7 apart
    out["dashed line near, counted from its chord"] = lambda: _chord_counted(G.DashedLine((0, 0, 0), (8e-7, 0, 0)))
    out["square"] = lambda: G.Square(1.0)
    out["square R"] = lambda: G.Square(side_length=R)
    maps = {
        "none": lambda p: p,
        "R": lambda p: p.scale(R, about_point=ORIGIN),
        "time": lambda p: p.scale(1.0 + 0.5 * X.time(), about_point=ORIGIN),
        "tracker": lambda p: p.scale(ValueTracker(1.0).value, about_point=ORIGIN),
        "const": lambda p: p.scale(X.const(50.0) + X.const(50.0), about_point=ORIGIN),
        "node const": lambda p: _node_scale(p, X.const(50.0) + X.const(50.0)),
        "node R": lambda p: _node_scale(p, R),
    }
    for gap in (0.0, 1e-13, 1e-12, 2e-12, 1e-9, 5e-9, 5e-8, 5e-7):
        for mn, m in maps.items():
            out[f"seam gap={gap} map={mn}"] = lambda gap=gap, m=m: m(_seam(_expr, gap))
        out[f"seam gap={gap} constant x100"] = lambda gap=gap: _seam(VMobject, gap).scale(100.0, about_point=ORIGIN)
    out.update(_reviewed())
    return out


def _reviewed() -> dict:
    """The review rounds' cases (a276ce1e, a061f492, a7f1a7fd, the fourth read)."""
    seam = [ORIGIN, 0.02 * UP, 0.02 * RIGHT, (5e-7, 0, 0)]

    def loop(mk, pending):
        p = mk()
        _cubic(p, (1, 1, 0), UP, UP, (2, 0, 0))
        _cubic(p, (2, 0, 2), UP, UP, (1 + 1e-12, 1, 0))
        _cubic(p, (5, 5, 0), (5, 6, 0), (6, 6, 0), (6, 5, 0))
        return p.start_new_path(pending)

    def subcurve(mk):
        p = mk()
        _cubic(p, (5, 5, 0), (5, 6, 0), (6, 6, 0), (6, 5, 0))
        _cubic(p, (1, 1, 0), UP, UP, (2, 0, 0))
        _cubic(p, (2, 0, 2), UP, UP, (1 + 1e-12, 1, 0))
        return p

    def anchor(mk):
        p = mk()
        _cubic(p, (0, 0, 0), (0, 0.01, 0), (0.02, 0.02, 0), (0.02, 0.01, 0))
        _cubic(p, (0.0200005, 0.01, 0), (0.01, -0.01, 0), (0, 0.005, 0), (0.0000005, 0, 0))
        return _node_scale(p, 100.0)

    def two_ends(mk, end):
        p = mk()
        _cubic(p, (1, 1, 0), UP, UP, (2, 0, 0))
        _cubic(p, (5, 5, 0), (5, 6, 0), (6, 6, 0), end)
        return p.start_new_path((7, 7, 0))

    def append_7e7():
        p = _expr()
        _cubic(p, ORIGIN, UP, UR, RIGHT)
        _cubic(p, (5, 5, 0), (5, 6, 0), (6, 6, 0), (7e-7, 0, 0))
        p.start_new_path((9, 9, 0)).scale(R, about_point=ORIGIN)
        other = _expr()
        other.add_cubic_bezier_curve(p.points[0], UP, UP, p.get_subpaths()[1][-1])
        p.append_vectorized_mobject(other)
        return p

    def reset():
        points = G.Circle(radius=R).points
        return G.Circle(radius=R)._set_points(points)

    out = {}
    for kind, mk in (("expression", _expr), ("constant", VMobject)):
        out[f"r1 node-scaled seam ({kind})"] = lambda mk=mk: _node_scale(mk().set_points_as_corners(seam), 100.0)
        out[f"r1 pending start ({kind})"] = lambda mk=mk: loop(mk, (1 + 1e-12, 1, 0)).scale(
            R if mk is _expr else 1.0, about_point=ORIGIN)
        out[f"r1 subcurve ({kind})"] = lambda mk=mk: subcurve(mk).scale(
            R if mk is _expr else 1.0, about_point=ORIGIN).get_subcurve(1 / 3, 1)
        out[f"r2 close_path anchor ({kind})"] = lambda mk=mk: anchor(mk)
        out[f"r2 both ends ({kind})"] = lambda mk=mk: two_ends(mk, (1 + 1e-12, 1, 0)).scale(
            R if mk is _expr else 1.0, about_point=ORIGIN)
        out[f"r3 7e-7 end ({kind})"] = lambda mk=mk: two_ends(mk, (7e-7, 0, 0)).scale(
            R if mk is _expr else 1.0, about_point=ORIGIN)
    out["r1 alias reset"] = reset
    out["r2 runtime node scale"] = lambda: _node_scale(_expr().set_points_as_corners([ORIGIN, RIGHT, UP, ORIGIN]), R)
    out["r3 const node scale"] = lambda: _node_scale(_expr().set_points_as_corners(seam), X.const(50.0) + X.const(50.0))
    out["r3 append 7e-7"] = append_7e7
    out["r4 arc start 2.0 R"] = lambda: G.Arc(radius=R, start_angle=2.0, angle=TAU)
    out["r4 node scale R 5e-7"] = lambda: _node_scale(
        _expr().set_points_as_corners([ORIGIN, RIGHT, UP, (5e-7, 0, 0)]), R)
    out["r4 shift -R"] = lambda: _expr().set_points_as_corners(
        [(3, 0, 0), (3, 1, 0), (3 + 2e-5, 0, 0)]).shift(point([-R, 0, 0]))
    out["r4 stretch R"] = lambda: _expr().set_points_as_corners([ORIGIN, RIGHT, UP, (0, 5e-7, 0)]).stretch(
        R, 0, about_point=ORIGIN)
    out["r4 arc start 1e5 R"] = lambda: G.Arc(radius=R, start_angle=100000.0, angle=TAU)
    out["r4 dashed unit circle"] = lambda: G.DashedVMobject(G.Circle())
    return out


def record() -> dict:
    out = {}
    for name, build in cases().items():
        shape = _guard(build)
        out[name] = shape if isinstance(shape, str) else [reads(p) for p in _paths(shape)]
    return out


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out", type=Path, default=FIXTURE)
    ap.add_argument("--trunk", required=True, help="the commit of the checkout whose palladion is imported")
    args = ap.parse_args()
    doc = {"generator": "python/palladion/mobject/tests/closure_reads.py", "values": list(VALUES),
           "trunk": args.trunk, "platform": PLATFORM, "float_env": float_env(), "recorder": recorder_id(),
           "cases": record()}
    args.out.write_text(json.dumps(doc, indent=1, sort_keys=True) + "\n")


if __name__ == "__main__":
    main()
