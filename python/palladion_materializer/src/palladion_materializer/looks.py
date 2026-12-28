"""What a person looks at before approving: a page for each asset that waits for a choice.

Pictures of one asset lie side by side. A mesh or a figure is drawn by the engine, all around, near and in motion (the SDK's ``assets.sheet``, run by
the scripts' interpreter); that page is kept with the candidate, goes into the lock entry when it is approved, and is no part of what the asset is.
A sound is heard: its takes are laid there as files that play.
"""

from __future__ import annotations

import hashlib
import os
import shlex
import shutil
import subprocess
import tempfile
from collections import Counter
from dataclasses import dataclass
from pathlib import Path
from typing import Iterable, Mapping

from . import ledger as L
from .blobstore.remote import RemoteError
from .codes import MaterializerError
from .core import Materializer
from .formats import files
from .formats.project import project_of_directory
from .formats.speech import FLICKS_PER_SECOND

SOLID = ("mesh", "skeleton", "made")
LONGEST_S = 900
ROW, WIDEST, GAP = 4, 3200, 12  # pictures in a row of a page, and its pixels across


@dataclass(frozen=True)
class Look:
    asset: str
    page: Path | None  # none: ``why``, or ``heard``
    blobs: tuple[str, ...]  # what lies on it, in its order: the hashes that ``approve`` takes
    why: str = ""
    lock_dir: Path | None = None  # what an approval is written into
    of: tuple[str, str, str] | None = None  # project, scene and asset
    heard: tuple[tuple[Path, str], ...] = ()  # of a sound, for each of ``blobs``: a file that plays, and how long it is
    note: str = ""  # what its recipe couldn't tell and an eye can

    def as_json(self) -> dict:
        return {"asset": self.asset, "page": str(self.page) if self.page else None, "blobs": list(self.blobs), **({"why": self.why} if self.why else {}),
                **({"files": [str(f) for f, _ in self.heard]} if self.heard else {}), **({"look_at": self.note} if self.note else {})}

    def line(self) -> str:
        if self.heard:
            return f"hear: {self.asset}: " + ", ".join(f"{f} ({lasts}) {b}" for (f, lasts), b in zip(self.heard, self.blobs))
        if self.page is None:
            return f"look: {self.asset}: no page of it ({self.why}); `candidates --export` copies it out: {self.blobs[0]}"
        return f"look: {self.asset}: {self.page}: " + ", ".join(f"{k} {b}" if len(self.blobs) > 1 else b for k, b in enumerate(self.blobs, 1)) + (f"; {self.note}" if self.note else "")

    def to_choose(self, command: str) -> list[str]:
        """What is typed to choose it, whole, a line for each that lies on the page."""
        if self.page is None and ("MODEL_NOT_DRAWN_YET:" in self.why or "MODEL_INVALID:" in self.why):
            return [f"{self.asset}: choose another piece or mend the source first: {self.why}"]
        lines = [f"{command} approve {shlex.quote(self.asset)} {b} {where(self.lock_dir)}" for b in self.blobs]
        page = f" ({shown(self.page)})" if self.page is not None else ""
        if self.heard:
            return [f"to take {self.asset}, by ear:", *(f"  {shown(f)} ({lasts}): {line}" for (f, lasts), line in zip(self.heard, lines))]
        if len(lines) == 1:
            return [f"to take {self.asset} as it is{page}:" + (f" {self.note}" if self.note else ""), f"  {lines[0]}"]
        return [f"to take one of the {len(lines)} of {self.asset}{page}:", *(f"  {k}: {line}" for k, line in enumerate(lines, 1))]


def shown(path: Path) -> str:
    """A path as it is typed from here."""
    here = Path.cwd()
    return shlex.quote(str(path.relative_to(here) if path.is_relative_to(here) else path))


def where(lock_dir: Path) -> str:
    """The option that names a lock directory: by its script, where there is one."""
    script = lock_dir.with_suffix(".py")
    return f"--scene {shown(script)}" if script.is_file() else f"--lock-dir {shown(lock_dir)}"


def looks(m: Materializer, rows: Iterable[L.Row], out: Path, python: str, env: Mapping[str, str] | None = None, near: Path | None = None) -> list[Look]:
    """A page for each asset of ``rows`` (``Materializer.candidates``) that has anything to see, as files under ``out``.
    ``near``: a folder of the checkout that is worked in, whose lock an approval is for (default: here)."""
    rows, pictures, sounds = list(rows), {}, {}
    made: list[L.Row] = []
    for r in rows:
        if r.kind == "image":
            pictures.setdefault(_thing(r), []).append(r)
        elif r.kind == "sound":
            sounds.setdefault(_thing(r), []).append(r)
        elif r.kind in SOLID:
            made.append(r)
    done, pages = [], _pages([*m.candidates(), *rows])
    for thing, takes in sounds.items():
        heard = []
        for r in takes:
            to = out / f"{pages[thing]}-{r.blob[7:15]}.{r.media['container']}"
            to.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(m.store.get(r.blob), to)
            heard.append((to, f"{r.media['duration_flicks'] / FLICKS_PER_SECOND:.3g} s of {r.call['spec']['duration_ms'] / 1000:g}"))
        done.append(Look(thing[2], None, tuple(r.blob for r in takes), lock_dir=_lock_of(m, takes[0], near), of=thing, heard=tuple(heard)))
    for (*_, asset), takes in pictures.items():
        to = out / f"{pages[_thing(takes[0])]}.png"
        _side_by_side([m.store.get(r.blob) for r in takes], to)
        done.append(Look(asset, to, tuple(r.blob for r in takes), lock_dir=_lock_of(m, takes[0], near), of=_thing(takes[0])))
    count = Counter(map(_thing, made))
    for r in made:
        to, why = out / (pages[_thing(r)] + (f"-{r.blob[7:15]}" if count[_thing(r)] > 1 else "") + ".png"), ""
        if (sheet := (r.extra or {}).get("sheet")) is None:
            m.say(f"{r.asset}: its page is being drawn")
            with tempfile.TemporaryDirectory(prefix="palladion-look-") as at:
                page, why = _drawn(m, r.blob, r.media, Path(at), python, env, (r.call["spec"].get("form") or {}).get("card"))
                sheet = None if page is None else _kept(m, r, page)
        if sheet is not None:
            to.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(m.store.get(sheet), to)
        done.append(Look(r.asset, to if sheet is not None else None, (r.blob,), why, _lock_of(m, r, near), _thing(r), note=((r.extra or {}).get("tools") or {}).get("look at", "")))
    return done


def _lock_of(m: Materializer, row: L.Row, near: Path | None) -> Path:
    """The lock directory of this checkout that a candidate is for; one of another project's, where it was asked for."""
    try:
        here = project_of_directory(near or Path.cwd())
    except MaterializerError:
        here = None
    if here is None or here.id != row.project:
        return Path(row.lock_dir)
    known = m.ledger.scene_lock(row.project, row.scene, "", record=False)
    return here.root / known if known else Path(row.lock_dir)


def _thing(row: L.Row) -> tuple[str, str, str]:
    return row.project, row.scene, row.asset


def _pages(waiting: Iterable[L.Row]) -> dict[tuple[str, str, str], str]:
    """What the page of each thing is called: as the thing is, and where others that wait would have the same page, after its scene, too, and
    by letters that are its own. Of all that waits, so that a page which is written later overwrites none that a choice is still made by."""
    plain = {t: t[2].replace("/", "-") for t in map(_thing, waiting)}
    many = Counter(plain.values())
    return {t: name if many[name] == 1 else f"{name}-{t[1][:40]}-{hashlib.sha256('/'.join(t).encode()).hexdigest()[:8]}" for t, name in plain.items()}


def _drawn(m: Materializer, blob: str, media: dict, at: Path, python: str, env: Mapping[str, str] | None, body=None) -> tuple[Path | None, str]:
    it = at / ("it" if files.is_list(media) else "it.glb")
    files.copy_out(blob, media, m.store, it)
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


def show_taken(m: Materializer, out: Path, lock, rid: str) -> None:
    """Where to see a picture that nobody was asked about, before what is made of it is there."""
    entry = lock.read_asset(rid)
    to = out / "taken" / f"{rid}.{entry['media']['container']}"
    to.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(m.store.get(entry["blob"]), to)
    m.say(f"{rid}: made from this picture: {shown(to)}")


def show_unfit(m: Materializer, out: Path, python: str | None, env: Mapping[str, str], lock, rid: str,
               picture: str | None, mesh: str | None) -> None:
    """Show the locked inputs even on a clone with no ledger. Offer only other takes of the very same picture request."""
    if picture and (entry := lock.read_asset(picture)):
        blobs = [entry["blob"]]
        for row in m.ledger.find("client_request_id = ?", (entry["provenance"]["client_request_id"],)):
            for take in m.ledger.find("project=? AND scene=? AND asset=? AND state IN (?, ?, ?)",
                                      (row.project, row.scene, picture, L.LOCKED, L.SUPERSEDED, L.DELIVERED)):
                if take.blob not in blobs and L.same_take(row, take) and m.store.has(take.blob):
                    blobs.append(take.blob)
        page = out / "unfit" / f"{picture}.png"
        _side_by_side([m.store.get(b) for b in blobs], page)
        m.say(f"{rid}: picture 1 is the one used: {shown(page)}")
        for n, blob in enumerate(blobs[1:], 2):
            m.say(f"To use picture {n} instead:\n  {m.command} approve {shlex.quote(picture)} {blob} {where(lock.path.absolute())}")
    if mesh and (entry := lock.read_asset(mesh)):
        if python is not None:
            with tempfile.TemporaryDirectory(prefix="palladion-look-") as at:
                sheet, why = _drawn(m, entry["blob"], entry["media"], Path(at), python, env)
                if sheet:
                    page = out / "unfit" / f"{mesh}.png"
                    page.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copyfile(sheet, page)
                    m.say(f"{rid}: the mesh from all sides: {shown(page)}")
                    return
                m.say(why)
        # A clone may have no ledger row for it. Copy what the lock names, not what this host bought.
        to = out / "unfit" / (mesh if files.is_list(entry["media"]) else f"{mesh}.glb")
        files.copy_out(entry["blob"], entry["media"], m.store, to)
        m.say(f"{rid}: the mesh: {shown(to)}")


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
    """Rows of at most ``ROW``, all as high as lets the widest keep within ``WIDEST``: whoever looks sees a wider page made small."""
    from PIL import Image, ImageDraw, ImageFont

    pictures = []
    for p in paths:
        with Image.open(p) as im:
            pictures.append(im.convert("RGB"))
    rows = [pictures[i:i + ROW] for i in range(0, len(pictures), ROW)]
    high = min([high, *(int((WIDEST - GAP * (len(r) - 1)) / sum(i.width / i.height for i in r)) for r in rows)])
    rows = [[i.resize((max(1, int(i.width * high / i.height)), high), Image.Resampling.LANCZOS) for i in r] for r in rows]
    page = Image.new("RGB", (max(sum(i.width for i in r) + GAP * (len(r) - 1) for r in rows), (high + 48) * len(rows)), (38, 40, 44))
    pen, k = ImageDraw.Draw(page), 0
    for n, row in enumerate(rows):
        x, y = 0, n * (high + 48)
        for im in row:
            page.paste(im, (x, y + 48))
            pen.text((x + 8, y + 6), str(k := k + 1), fill=(235, 236, 238), font=ImageFont.load_default(32))
            x += im.width + GAP
    to.parent.mkdir(parents=True, exist_ok=True)
    page.save(to)
