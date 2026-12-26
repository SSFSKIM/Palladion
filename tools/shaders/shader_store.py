"""What pld_shaderc made, kept per machine by the content that made it, so that a machine's checkouts compile a shader
module once between them (pld_shaderc.py, its `compile` and `gpu` commands).

An entry is found in two steps, since the files a module imports are known only once it is compiled:
- the key: the command (its mode, options, and the places of the module and the include directories in the checkout),
  the bytes of this toolchain, and which slangc, spirv-val and spirv-cross run;
- under it, one entry for each set of files an earlier compile read: their places in the checkout and their bytes'
  hashes, and the places where another file of the same name would have been looked for and none stood (a file added
  there may be found instead). An entry is a hit when every file is here with those bytes and every such place is
  still empty.

An entry is one zip: that list, and the files the compile wrote, whose checksums a read verifies (a machine that lost
power can hold a file of zeros). It is written under a temporary name and renamed into place whole. A module outside the
checkout, or one of whose files changed while it compiled, is not kept.

The store is $PALLADION_SHADER_STORE (default ~/.local/share/palladion-shader-store), bounded by
$PALLADION_SHADER_STORE_GB (default STORE_GB): past that the entries least recently used go. It is off in CI (`CI` set:
every runner starts empty) and with PALLADION_NO_SHADER_STORE.
"""
from __future__ import annotations

import contextlib
import hashlib
import json
import os
import shutil
import sys
import time
import zipfile
import zlib
from pathlib import Path

FORMAT = 1  # raise when what an entry holds or what keys it changes
STORE_GB = 4  # an entry is about 0.3 MB, a checkout's modules together about 100 MB (2026-12-25)
EVICT_EVERY_S = 3600


def store_dir() -> Path | None:
    if os.environ.get("CI") or os.environ.get("PALLADION_NO_SHADER_STORE"):
        return None
    return Path(os.environ.get("PALLADION_SHADER_STORE") or Path.home() / ".local/share/palladion-shader-store")


def sha(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def tool_identity(name: str) -> list:
    """Which program runs: the dependency install names a package's directory by its content."""
    path = Path(shutil.which(name) or name).resolve()
    st = path.stat()
    return [str(path), st.st_size, st.st_mtime_ns]


class Store:
    """One command's entries. `root` is the checkout; `command` what else the outputs depend on, as JSON values."""

    def __init__(self, store: Path, root: Path, src: Path, includes: list[str], tools: list[str], toolchain: list[Path],
                 command: list):
        self.root = root
        self.started = time.time_ns()
        self.dirs = [src.resolve().parent, *(Path(i).resolve() for i in includes)]
        key = [FORMAT, command, self.place(src), [self.place(d) for d in self.dirs], [sha(p) for p in toolchain],
               [tool_identity(t) for t in tools]]
        self.dir = store / hashlib.sha256(json.dumps(key).encode()).hexdigest()[:40]

    def place(self, path: str | Path) -> str:
        """A file's place in the checkout. ValueError for one outside it."""
        return Path(path).resolve().relative_to(self.root).as_posix()

    def other_places(self, files: list[Path]) -> set[Path]:
        """Where another file of the same name as one of `files` could have been found."""
        dirs = list(dict.fromkeys([*self.dirs, *(f.parent for f in files)]))
        names = {f.relative_to(d) for f in files for d in dirs if f.is_relative_to(d)}
        return {d / n for d in dirs for n in names} - set(files)

    def fetch(self, out_dir: Path) -> list[Path] | None:
        """Put a hit's outputs into `out_dir` and return the files its compile read, here; None on a miss."""
        hashes: dict[str, str | None] = {}

        def here(place: str) -> str | None:
            if place not in hashes:
                try:
                    hashes[place] = sha(self.root / place)
                except OSError:
                    hashes[place] = None
            return hashes[place]

        entries = []
        with contextlib.suppress(OSError):
            entries = sorted(self.dir.glob("*.zip"), key=lambda e: -e.stat().st_mtime_ns)
        for entry in entries:
            try:
                with zipfile.ZipFile(entry) as z:
                    listed = json.loads(z.read("entry.json"))
                    if (any(here(p) != h for p, h in listed["read"])
                            or any((self.root / p).exists() for p in listed["empty"])):
                        continue
                    outputs = {n: z.read(n) for n in listed["outputs"]}
            except FileNotFoundError:  # evicted meanwhile
                continue
            except (OSError, ValueError, KeyError, EOFError, NotImplementedError, zipfile.BadZipFile, zlib.error):
                with contextlib.suppress(OSError):
                    entry.unlink()
                continue
            for name, data in outputs.items():
                place = out_dir / name
                if not place.exists() or place.read_bytes() != data:  # an unchanged source is not compiled again
                    place.write_bytes(data)
            with contextlib.suppress(OSError):
                os.utime(entry)
            return [self.root / p for p, _ in listed["read"]]
        return None

    def keep(self, files: list[Path], outputs: list[Path]) -> None:
        """Keep what a compile that read `files` wrote. Never fails a build."""
        try:
            files = list(dict.fromkeys(f.resolve() for f in files))
            places = self.other_places(files)
            empty = {p for p in places if not p.exists()}
            for f in [*files, *(places - empty)]:  # a file passed over was there before, or the compile may have missed it
                st = f.stat()
                if max(st.st_mtime_ns, st.st_ctime_ns) >= self.started:
                    return
            listed = {"read": [[self.place(f), sha(f)] for f in files],
                      "empty": sorted(p.relative_to(self.root).as_posix() for p in empty),
                      "outputs": [o.name for o in outputs]}
            text = json.dumps(listed)
            self.dir.mkdir(parents=True, exist_ok=True)
            entry = self.dir / f"{hashlib.sha256(text.encode()).hexdigest()[:40]}.zip"
            part = self.dir / f".{entry.stem}.{os.getpid()}"
            try:
                with zipfile.ZipFile(part, "w", zipfile.ZIP_DEFLATED, compresslevel=1) as z:
                    z.writestr("entry.json", text)
                    for o in outputs:
                        z.write(o, o.name)
                os.replace(part, entry)
            finally:
                part.unlink(missing_ok=True)
            self.evict()
        except (OSError, ValueError) as e:
            print(f"pld_shaderc: not kept in the shader store: {e}", file=sys.stderr)

    def evict(self) -> None:
        """At most once an hour: the entries least recently used, down to the cap, and what a killed fill left."""
        store, now = self.dir.parent, time.time()
        stamp = store / "evicted"
        with contextlib.suppress(FileNotFoundError):
            if now - stamp.stat().st_mtime < EVICT_EVERY_S:
                return
        stamp.touch()
        entries = []
        for f in store.glob("*/*"):
            with contextlib.suppress(OSError):
                st = f.stat()
                if f.suffix == ".zip":
                    entries.append((st.st_mtime, st.st_size, f))
                elif now - st.st_mtime > 86400:
                    f.unlink()
        left = sum(size for _, size, _ in entries) - float(os.environ.get("PALLADION_SHADER_STORE_GB", STORE_GB)) * 1e9
        for _, size, f in sorted(entries, key=lambda e: e[0]):
            if left <= 0:
                break
            with contextlib.suppress(OSError):
                f.unlink()
                left -= size
