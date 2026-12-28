"""An asset as a figure that acts: `P.Figure(nurse)`. Its file, or its stand-in's, becomes a figure's folder, with the card of its kind.

A person's card is drafted from the names of its bones (`figures.vrm`), and what was measured on the generated body is laid over that; a creature's
comes with it. Both have the name of the asset, so the unrest that a figure has of itself is the same before and after it is there."""

from __future__ import annotations

import atexit
import functools
import hashlib
import re
import shutil
import tempfile
import tomllib
from pathlib import Path

import numpy as np


def folder(asset) -> str:
    """The figure's folder of an asset as it stands now, made once; the scene shows the asset from here on."""
    from palladion_materializer import bodies, standin_figures

    if "card" not in asset.form:
        raise TypeError(f"P.Figure: {asset._not_drawn}; a figure is a person or a creature")
    data, beside = asset._shown()
    if asset.bound:
        card = tomllib.loads(beside["card.toml"].read_text()) if "card.toml" in beside else {}
        card |= _without(asset.form, card)
    else:
        card = standin_figures.card(asset.form) or {}
    name = re.sub(r"[^\w.-]", "_", asset.asset_id.rsplit("/", 1)[-1])
    return str(_made(name, data, bodies.scaled(card, asset.scaled), asset.scaled, _sockets(asset.form), asset.asset_id))


def _made(name: str, data: bytes, card: dict, by: float, sockets: dict, called: str) -> Path:
    from palladion.figures.stage import _text

    key = hashlib.sha256(repr((_text(), _own(), name, hashlib.sha256(data).hexdigest(), card, by, sockets)).encode()).hexdigest()[:40]
    at = _home() / "assets" / key / name
    if at.exists():
        return at
    at.parent.parent.mkdir(parents=True, exist_ok=True)
    new = Path(tempfile.mkdtemp(prefix=f"{key}.", dir=at.parent.parent))
    try:
        _write(new / name, data, card, by, sockets, called)
        try:
            new.replace(at.parent)
        except OSError:  # another build was first
            if not at.exists():
                raise
    finally:
        shutil.rmtree(new, ignore_errors=True)
    return at


def _write(at: Path, data: bytes, card: dict, by: float, sockets: dict, called: str) -> None:
    from palladion.figures import vrm
    from palladion_materializer import bodies

    glb = at.parent / "it.glb"
    glb.write_bytes(data)
    source = vrm.Source(glb)
    if by != 1:
        source = vrm.Source(glb, height=by * float(np.ptp(np.concatenate([m["points"][:, 2] for m in source.meshes.values()]))))
    glb.unlink()
    if not source.human and not card.get("body"):
        raise ValueError(f"P.Figure: {called!r} has no bones that a figure acts with: it was made without a skeleton. P.Model shows it as it stands")
    source.used |= {j for s in source.file.json.get("skins", ()) for j in s["joints"]}  # its card speaks of each, of a tail's last that moves nothing too
    source.write(at)
    path = at / f"{at.name}.card.toml"
    drafted = path.read_text()
    whole = bodies.laid_over(tomllib.loads(drafted), card)
    low = min(float(m["points"][:, 2].min()) for m in source.meshes.values())
    if abs(low) > 1e-3 * max(float(np.ptp(m["points"], axis=0).max()) for m in source.meshes.values()):  # its origin is its middle, its top or a place of it
        whole["ground"] = round(low, 5)
    if sockets:
        whole["places"] = {**whole.get("places", {}), **{n: [_bone_at(source, p), *p] for n, p in sockets.items()}}
    if whole != tomllib.loads(drafted):
        path.write_text(bodies.toml(whole, *(line[2:] for line in drafted.splitlines()[:1] if source.human)))


def _without(form: dict, card: dict) -> dict:
    """What hangs from its stand-in and not from it, of which a script may go on speaking (`loose=`)."""
    from palladion_materializer import standin_figures

    gone = [n for n in (standin_figures.card(form) or {}).get("hangs", {}) if n not in card.get("hangs", {})]
    return {"lacks": gone} if gone else {}


def _sockets(form: dict) -> dict:
    """The points that the author gave names, `places={"badge": (.08, -.1, 1.3)}`: places of the figure like its own, about its origin."""
    from palladion_materializer.standin_figures import origin

    return {p["name"]: [float(v) - o for v, o in zip(p["box"][0], origin(form))] for p in form["parts"] if "box" in p and p["box"][0] == p["box"][1]}


def _bone_at(source, p) -> str:
    """The bone that moves the skin most that is nearest to a point."""
    best = None
    for m in source.meshes.values():
        far = np.linalg.norm(m["points"] - p, axis=1)
        i = int(far.argmin())
        if best is None or far[i] < best[0]:
            best = far[i], source.names[int(m["bones"][i][int(m["weights"][i].argmax())])]
    return best[1]


@functools.lru_cache(None)
def _own() -> str:
    from palladion_materializer import bodies, resting, standin_figures

    return hashlib.sha256(b"".join(Path(f).read_bytes() for f in (__file__, bodies.__file__, resting.__file__, standin_figures.__file__))).hexdigest()


def _home() -> Path:
    """The results' store of the project; without one (`--no-cache`), a folder that goes with this run."""
    from palladion.figures.stage import _kept
    from palladion.results import _store

    store = _store(_kept)
    return _passing() if store is None else store.root / "figures"


@functools.lru_cache(None)
def _passing() -> Path:
    at = Path(tempfile.mkdtemp(prefix="palladion-figures-"))
    atexit.register(shutil.rmtree, at, ignore_errors=True)
    return at


__all__ = ["folder"]
