"""What a person looks at before approving: a page for each asset that waits for a choice.

Pictures of one asset lie side by side. A mesh or a figure is drawn by the engine, all around, near and in motion (the SDK's ``assets.sheet``, run by
the scripts' interpreter); that page is kept with the candidate, goes into the lock entry when it is approved, and is no part of what the asset is.
"""

from __future__ import annotations

import os
import shutil
import subprocess
import tempfile
from dataclasses import dataclass
from pathlib import Path
from typing import Iterable, Mapping

from . import ledger as L
from .blobstore.remote import RemoteError
from .core import Materializer
from .formats import files

SOLID = ("mesh", "skeleton", "made")
LONGEST_S = 900


@dataclass(frozen=True)
class Look:
    asset: str
    page: Path | None  # none: ``why``
    blobs: tuple[str, ...]  # what lies on it, in its order: the hashes that ``approve`` takes
    why: str = ""

    def as_json(self) -> dict:
        return {"asset": self.asset, "page": str(self.page) if self.page else None, "blobs": list(self.blobs), **({"why": self.why} if self.why else {})}

    def line(self) -> str:
        if self.page is None:
            return f"look: {self.asset}: no page of it ({self.why}); `candidates --export` copies it out: {self.blobs[0]}"
        return f"look: {self.asset}: {self.page}: " + ", ".join(f"{k} {b}" if len(self.blobs) > 1 else b for k, b in enumerate(self.blobs, 1))


def looks(m: Materializer, rows: Iterable[L.Row], out: Path, python: str, env: Mapping[str, str] | None = None) -> list[Look]:
    """A page for each asset of ``rows`` (``Materializer.candidates``) that has anything to see, as files under ``out``."""
    pictures: dict[tuple, list[L.Row]] = {}
    made: list[L.Row] = []
    for r in rows:
        if r.kind == "image":
            pictures.setdefault((r.project, r.scene, r.asset), []).append(r)
        elif r.kind in SOLID:
            made.append(r)
    done = []
    for (_, _, asset), takes in pictures.items():
        to = _file(out, asset)
        _side_by_side([m.store.get(r.blob) for r in takes], to)
        done.append(Look(asset, to, tuple(r.blob for r in takes)))
    count = {a: sum(r.asset == a for r in made) for a in {r.asset for r in made}}
    for r in made:
        to, why = _file(out, r.asset, r.blob[7:15] if count[r.asset] > 1 else ""), ""
        if (sheet := (r.extra or {}).get("sheet")) is None:
            with tempfile.TemporaryDirectory(prefix="palladion-look-") as at:
                page, why = _drawn(m, r, Path(at), python, env)
                sheet = None if page is None else _kept(m, r, page)
        if sheet is not None:
            to.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(m.store.get(sheet), to)
        done.append(Look(r.asset, to if sheet is not None else None, (r.blob,), why))
    return done


def _file(out: Path, asset: str, more: str = "") -> Path:
    return out / (asset.replace("/", "-") + (f"-{more}" if more else "") + ".png")


def _drawn(m: Materializer, row: L.Row, at: Path, python: str, env: Mapping[str, str] | None) -> tuple[Path | None, str]:
    it = at / "it"
    if files.is_list(row.media):
        for f in files.read_files(row.blob, m.store)["files"]:
            to = it / f["path"]
            to.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(m.store.get(f["blob"]), to)
    else:
        it = at / "it.glb"
        shutil.copyfile(m.store.get(row.blob), it)
    body = (row.call["spec"].get("form") or {}).get("card")
    try:
        ran = subprocess.run([python, "-m", "palladion.assets.sheet", str(it), "--out", str(at / "out"), *(["--body", body] if body else [])],
                             env=None if env is None else dict(env), cwd=os.sep, capture_output=True, text=True, timeout=LONGEST_S)
    except (OSError, subprocess.TimeoutExpired) as e:
        return None, f"the engine did not draw it: {e}"
    page = at / "out" / "sheet.storyboard.1.png"
    if ran.returncode or not page.is_file():
        said = (ran.stderr or ran.stdout).strip().splitlines()
        return None, "the engine did not draw it: " + (said[-1] if said else f"status {ran.returncode}")
    return page, ""


def _kept(m: Materializer, row: L.Row, page: Path) -> str:
    """The page in the store; the candidate names it once the remote has it too, since a lock entry's blobs are fetched from there."""
    sheet = m.store.put_file(page)
    try:
        if m.remote is not None:
            m.remote.push_blob(sheet, m.store.get(sheet))
            m.ledger.sheet(row.id, sheet)
    except RemoteError:
        pass  # drawn again next time
    return sheet


def _side_by_side(paths: list[Path], to: Path, high: int = 900) -> None:
    from PIL import Image, ImageDraw, ImageFont

    shown = []
    for p in paths:
        with Image.open(p) as im:
            shown.append(im.convert("RGB").resize((max(1, round(im.width * high / im.height)), high), Image.Resampling.LANCZOS))
    page = Image.new("RGB", (sum(i.width for i in shown) + 12 * (len(shown) - 1), high + 48), (38, 40, 44))
    pen, x = ImageDraw.Draw(page), 0
    for k, im in enumerate(shown, 1):
        page.paste(im, (x, 48))
        pen.text((x + 8, 6), str(k), fill=(235, 236, 238), font=ImageFont.load_default(32))
        x += im.width + 12
    to.parent.mkdir(parents=True, exist_ok=True)
    page.save(to)
