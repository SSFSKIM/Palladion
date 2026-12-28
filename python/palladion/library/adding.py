"""Makes an entry of the library: measures the files, draws its page, writes `entries/<name>.json`, and lays out what to upload.

    python3 -m palladion.library add nurse FROM --kind person --words "a night nurse of fifty with tired, kind eyes, in blue scrubs"
        --licence CC0-1.0 --credit nobody --source "made for Palladion" --made "FLUX.2 klein picture, Pixal3D, our person recipe 4"

FROM is a figure's folder (`<name>.rig.json` and what goes with it), a GLB, a folder with one GLB and what it needs (`card.toml`), or
a made asset by its lock and its name there, `cast.lock:people/nurse`, which says by itself how it was made. The page is drawn by the
engine; one that `python3 -m palladion.assets.sheet` drew elsewhere is `--page FILE`. Nothing is uploaded.
`check` then says whether each file of the entries is public, before they are committed."""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import tomllib
from pathlib import Path

import numpy as np

from palladion import library
from palladion.figures.files import PARTS
from palladion_materializer import signs

MOST = 70_000_000  # a person with a face for close-ups has 40 to 66 MB; the first use waits some seconds for it, once
SMALL = 240
RESERVED = {"add", "check", "credits", *library.KINDS}


class Refused(SystemExit):
    """Why an entry isn't made."""


def main(argv: list[str]) -> int:
    p = argparse.ArgumentParser(prog=f"{library.LISTS} add", description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("name", help="what a script calls it, for good: small letters, digits and hyphens")
    p.add_argument("given", metavar="FROM")
    p.add_argument("--kind", required=True, choices=library.KINDS)
    p.add_argument("--words", required=True, help="what it is, in words that somebody would look for")
    p.add_argument("--licence", default="", help="its short name, as CC0-1.0 or CC-BY-4.0")
    p.add_argument("--limits", help="what its maker's terms keep whoever uses it from, in a sentence, where the licence's name doesn't say it")
    p.add_argument("--source", default="", help="where it comes from: an address, or who made it")
    p.add_argument("--credit", default="", help='the line of the end titles that the licence asks for, as "Rain by Blender Studio, CC BY 4.0", or nobody')
    p.add_argument("--made", help="how it was made")
    p.add_argument("--better-than", metavar="NAME", help="the one that the list shows no longer, since this is better")
    p.add_argument("--large", action="store_true", help=f"take it though it is above {MOST / 1e6:.0f} MB")
    p.add_argument("--page", type=Path, help="its page, drawn already")
    p.add_argument("--out", type=Path, default=Path("library-files"), help="where the files to upload are laid (library-files)")
    told = p.parse_args(argv)
    e, at = add(**vars(told))
    print(f"{at}: {e['words']}, {' x '.join(f'{v:.3g}' for v in e['size'])} m, {e['triangles']:,} triangles, {library._large(_bytes(e))}"
          + (f", with {', '.join(e['can'])}" if e["can"] else ""))
    print(f"Look at it as an author does: PALLADION_LIBRARY={told.out.resolve()} {library.LISTS} {e['name']}")
    print(f"Then upload what lies in {told.out}, each file under the name it has (gh release upload <tag> {told.out}/*), where `SOURCES` in {library.__file__} says, and commit the entry once this finds them: {library.LISTS} check {e['name']}")
    return 0


def add(name: str, given: str, *, kind: str, words: str, licence: str, source: str, credit: str = "", limits: str | None = None, made: str | None = None,
        better_than: str | None = None, large: bool = False, page: Path | None = None, out: Path) -> tuple[dict, Path]:
    there = library.entries()
    if not library.NAME.fullmatch(name) or name in RESERVED:
        raise Refused(f"{name!r}: a name is small letters and digits, with single hyphens between, and none of {', '.join(sorted(RESERVED))}")
    if name in there:
        raise Refused(f"{name!r} is there, and a name means the same files for good, since finished films use it. A better one is a new entry: "
                      f"{_next(name, there)} --better-than {name}")
    if better_than is not None and better_than not in there:
        raise Refused(f"--better-than {better_than}: there is no such entry")
    if not licence.strip() or not source.strip():
        raise Refused("say its --licence and its --source: nothing is given to others without them")
    if not credit.strip() or credit == "nobody" and re.search(r"\bBY\b", licence.upper()):
        raise Refused(f"say --credit: the line that {licence} asks for in the end titles" + (", since it asks that somebody is named" if credit else ", or nobody"))
    with tempfile.TemporaryDirectory(prefix="palladion-library-") as tmp:
        files, drawn, how, inherited = _given(given, Path(tmp) / "it")
        if not (made := made or how):
            raise Refused("say how it was --made")
        rows = {n: _row(p) for n, p in files.items()}
        if (much := sum(r["bytes"] for r in rows.values())) > MOST and not large:
            raise Refused(f"it is {much / 1e6:.1f} MB, more than the {MOST / 1e6:.0f} MB that the first use of a name may fetch: thin it "
                          f"({', '.join(f'{n} {library._large(r['bytes'])}' for n, r in rows.items())}), or say --large")
        folder = Path(tmp) / "it" / name
        _folder(folder, files)
        size, triangles, acts, can = _measured(folder, files, kind)
        page = _page(page or drawn, folder, Path(tmp), kind if acts else None)
        pictures = {"page": page, "small": _small(page, Path(tmp) / "small.png")}
        e = {"kind": kind, "words": words, "size": size, "triangles": triangles, "acts": acts, "can": can, "licence": licence, **({"limits": limits} if limits else {}), "source": source,
             "credit": None if credit == "nobody" else credit, "made": made, **({"better_than": better_than} if better_than else {}), "files": rows,
             **{n: _row(p) for n, p in pictures.items()}}
        marks = (signs.file(files["model.glb"], files) if "model.glb" in files else
                 json.loads(files["rig.json"].read_text()).get("signs", []))
        if statements := signs.merge(inherited, marks):
            e["signs"] = statements
        out.mkdir(parents=True, exist_ok=True)
        for p in (*files.values(), *pictures.values()):
            shutil.copyfile(p, out / _row(p)["sha256"])
    at = library.ENTRIES / f"{name}.json"
    at.parent.mkdir(exist_ok=True)
    with open(at, "x") as f:
        f.write(json.dumps(e, indent=1, ensure_ascii=False) + "\n")
    return {"name": name, **e}, at


def check(names: list[str]) -> int:
    """Whether `SOURCES` gives every file of these entries, or of all, whole; nothing is kept."""
    there, lacks = library.entries(), 0
    for n in names or there:
        if n not in there:
            raise Refused(f"{n!r}: there is no such entry")
        for what, row in {**there[n]["files"], "the page": there[n]["page"], "the small picture": there[n]["small"]}.items():
            why = []
            for source in library.SOURCES:
                try:
                    if hashlib.sha256(library._from(source, row)).hexdigest() == row["sha256"]:
                        break
                    why.append(f"{source}: another file")
                except OSError as x:
                    why.append(f"{source}: {x}")
            else:
                lacks += 1
                print(f"{n}: {what} ({row['sha256']}) is not to be had: {'; '.join(why) or 'SOURCES is empty'}")
    print(f"{lacks} files are missing" if lacks else f"all files of {len(names or there)} entries are there")
    return int(lacks > 0)


def _next(name: str, there) -> str:
    base, k = re.sub(r"-\d+$", "", name), 2
    while f"{base}-{k}" in there:
        k += 1
    return f"{base}-{k}"


def _row(p: Path) -> dict:
    data = p.read_bytes()
    return {"sha256": hashlib.sha256(data).hexdigest(), "bytes": len(data)}


def _bytes(e: dict) -> int:
    return sum(r["bytes"] for r in e["files"].values())


# -- what is given -------------------------------------------------------------------------
def _given(given: str, to: Path) -> tuple[dict[str, Path], Path | None, str | None, list]:
    """Its files by their names in the entry, a page that was drawn of it already, and how it was made, where that is known, and signs from the lock."""
    lock, _, asset = given.rpartition(":")
    if lock and (Path(lock) / "lock.json").is_file():
        return _made(Path(lock), asset, to / "given")
    at = Path(given).expanduser()
    if rigs := sorted(at.glob("*.rig.json")) if at.is_dir() else []:
        if len(rigs) > 1:
            raise Refused(f"{at}: more than one figure lies there")
        stem = rigs[0].name.removesuffix(".rig.json")
        files = {n: at / f"{stem}.{n}" for n in PARTS}
        if not files["card.toml"].exists():  # one of ours, whose card came with the engine: the entry keeps it as it is now
            files["card.toml"] = Path(library.__file__).parents[1] / "figures/cards" / f"{stem}.card.toml"
        if lacks := [n for n in ("skin.npz", "card.toml") if not files[n].exists()]:
            raise Refused(f"{at}: a figure's folder has {stem}.{lacks[0]} as well")
        if rest := sorted(p.name for p in at.iterdir() if p not in files.values() and not p.name.startswith(".")):
            raise Refused(f"{at} holds {', '.join(rest)}, which this engine reads of no figure, so an entry of it might lack something. Give a folder "
                          f"without that, or, if a figure is to have it, add it to PARTS in palladion/figures/files.py")
        return {n: p for n, p in files.items() if p.exists()}, None, None, []
    if at.is_dir():
        main = sorted(at.glob("*.glb"))
        if len(main) != 1:
            raise Refused(f"{at}: neither one *.rig.json nor one *.glb lies there")
        return {"model.glb": main[0], **{str(p.relative_to(at)): p for p in sorted(at.rglob("*"))
                                         if p.is_file() and p != main[0] and not any(q.startswith(".") for q in p.relative_to(at).parts)}}, None, None, []
    if at.suffix.lower() == ".glb" and at.is_file():
        return {"model.glb": at}, None, None, []
    raise Refused(f"{given}: neither a figure's folder, nor a GLB or a folder with one, nor <lock>:<asset>")


def _made(lock: Path, asset: str, to: Path) -> tuple[dict[str, Path], Path | None, str, list]:
    """A made asset as its lock and the store have it."""
    from palladion_materializer.blobstore import BlobStore
    from palladion_materializer.codes import MaterializerError
    from palladion_materializer.formats import LockDirectory, lay_out
    from palladion_materializer.formats.files import is_list, read_files

    held, store = LockDirectory(lock), BlobStore.default()

    def sound(blob: str, size: int | None = None) -> Path:
        try:
            return store.check(blob, size=size, digest=True)
        except MaterializerError as x:
            raise Refused(f"{asset!r} of {lock}: {x}") from None

    entry = held.read_asset(asset)
    if entry is None:
        raise Refused(f"{lock} has no {asset!r}, but {', '.join(held.asset_ids()) or 'nothing'}")
    sound(entry["blob"])
    if is_list(entry["media"]):
        for r in read_files(entry["blob"], store)["files"]:
            sound(r["blob"], r["size"])
        main = lay_out(entry["blob"], store, to)
        files = {"model.glb": main, **{str(p.relative_to(to)): p for p in sorted(to.rglob("*")) if p.is_file() and p != main}}
    else:
        files = {"model.glb": store.get(entry["blob"])}
    how = []
    for n in held.asset_ids():
        if n == asset or n.startswith(asset + "/"):
            x = held.read_asset(n)
            how.append(f"{n.removeprefix(asset + '/') if n != asset else 'the whole'}: " + (
                f"our recipe {x['recipe']['name']} {x['recipe']['version']}" if x["kind"] == "made" else x["request"]["spec"]["model"]))
    sheet = entry.get("sheet")
    return files, sound(sheet) if sheet and store.has(sheet) else None, "; ".join(how), entry["media"].get("signs", [])


def _folder(to: Path, files: dict[str, Path]) -> None:
    """The files as whoever opens a folder finds them."""
    for n, p in files.items():
        at = to / (f"{to.name}.{n}" if "rig.json" in files else n)
        at.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(p, at)


# -- what it is ----------------------------------------------------------------------------
def _measured(folder: Path, files: dict[str, Path], kind: str) -> tuple[list[float], int, bool, list[str]]:
    """Its size in metres as it stands, its triangles, whether it acts, and what it can do then."""
    from palladion.figures.vrm import Glb

    model = folder / "model.glb"
    if model.exists():
        said = Glb(model).json.get("extensions", {})
        if not ("card.toml" in files or "VRM" in said or "VRMC_vrm" in said):
            if kind in ("person", "creature"):
                raise Refused(f"a {kind} acts, and this one has neither bones that go by VRM's names nor a card.toml beside it. A statue is a thing")
            return *_standing(model, files), False, []
        from palladion.assets.figures import _made as figure

        card = folder / "card.toml"
        folder = figure(folder.name, model.read_bytes(), tomllib.loads(card.read_text()) if card.exists() else {}, 1.0, {}, folder.name)
    from palladion.figures.figure import Figure

    F = Figure(str(folder))
    low, high = F.size
    seen = [m for n, m in F.file.skins.meshes.items() if n not in F.card.hidden]
    says = dict(line.split(": ", 1) for line in F.words().splitlines()[1:])
    has = lambda what, word: word in says.get(what, "").split(", ")  # noqa: E731
    can = [n for n, yes in (("face", has("eyes", "shut")), ("speech", has("mouth", "ah")), ("hands", "how a hand is held" in says), ("wings", has("its own words", "wings open"))) if yes]
    return [round(float(v), 3) for v in high - low], int(sum((m.face_sizes - 2).sum() for m in seen)), True, can


def _standing(model: Path, files: dict[str, Path]) -> tuple[list[float], int]:
    """Of one that stands still, as `P.Model` brings it, which has to need no word of the author's for that."""
    import palladion as P
    from palladion.assets.sheet import _Candidate
    from palladion.three_d import gltf

    try:
        found = gltf.read(model.read_bytes(), lambda beside: files[os.path.normpath(beside)].read_bytes())
    except KeyError as x:
        raise Refused(f"its GLB names {x.args[0]!r}, which isn't beside it") from None
    except gltf.GltfError as x:
        raise Refused(f"its GLB can't be read: {x}") from None
    if found.lacks:
        raise Refused(f"its GLB has {', '.join(found.lacks)}, which the engine doesn't draw yet: bring it without")
    m = P.Model(_Candidate(model, files))
    low, high = (np.array([float(m.get_critical_point(d * w)[i]) for i, w in enumerate(np.eye(3))]) for d in (-1, 1))
    count = lambda parts: sum(sum(len(q.mesh[1]) // 3 for q in p.pieces) + count(p.children) for p in parts)  # noqa: E731
    return [round(float(v), 3) for v in high - low], int(count(found.parts))


# -- its pictures --------------------------------------------------------------------------
def _page(given: Path | None, folder: Path, tmp: Path, body: str | None) -> Path:
    """Twelve pictures of it, as whoever approves a made asset sees it, small enough to be fetched for a look."""
    if given is None:
        ran = subprocess.run([sys.executable, "-m", "palladion.assets.sheet", str(folder), "--out", str(tmp / "drawn"), *(["--body", body] if body else [])],
                             cwd=tmp, capture_output=True, text=True)
        given = tmp / "drawn" / "sheet.storyboard.1.png"
        if ran.returncode or not given.is_file():
            raise Refused("its page wasn't drawn, which takes the built engine and a graphics card (or say --page): " + ((ran.stderr or ran.stdout).strip().splitlines() or [f"status {ran.returncode}"])[-1])
    out = tmp / "page.jpg"
    _ffmpeg("-i", str(given), "-frames:v", "1", "-q:v", "3", str(out))
    return out


def _small(page: Path, to: Path) -> Path:
    """The first picture of its page, for the page of all."""
    from palladion.figures import draft

    raw = _ffmpeg("-i", str(page), "-vf", f"crop='min(iw/4,ih)':'min(iw/4,ih)':0:0,scale={SMALL}:{SMALL}:flags=area", "-frames:v", "1", "-f", "rawvideo", "-pix_fmt", "rgb24", "-")
    draft.write_png(to, np.frombuffer(raw, np.uint8).reshape(SMALL, SMALL, 3))
    return to


def _ffmpeg(*said: str) -> bytes:
    ran = subprocess.run(["ffmpeg", "-v", "error", "-y", *said], capture_output=True, stdin=subprocess.DEVNULL)
    if ran.returncode:
        raise Refused(f"ffmpeg: {ran.stderr.decode().strip()}")
    return ran.stdout


__all__ = ["add", "main"]
