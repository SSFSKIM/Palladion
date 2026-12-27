"""The files a shader is made of, and the pictures it reads, as the package holds them."""

from __future__ import annotations

import contextlib
import functools
import hashlib
import os
import re
import shutil
import subprocess
import tempfile
from pathlib import Path, PurePosixPath

import numpy as np

PICTURES = {".png", ".jpg", ".jpeg", ".webp", ".tif", ".tiff", ".bmp", ".gif"}
read: dict[str, None] = {}  # the first file of each shader this process has read, which the daemon then watches
LARGEST = 16384  # texels along a side: what every device takes

# A comment, a string, or a line that names another file.
_TOKENS = re.compile(r'//[^\n]*|/\*.*?\*/|(?P<named>\b(?:import|__include|__exported\s+import)\s+(?:"[^"\n]+"|[\w.]+)'
                     r'|#\s*include\s*["<][^">\n]+[">])|"(?:\\.|[^"\\\n])*"', re.DOTALL)
_NAME = re.compile(r'(?:import|__include|include)\s*["<]?(?P<name>[^">\s]+)')


def found(file, what: str, site: str) -> Path:
    """`file` as an author names it at a line of the script `site` (`files.found`)."""
    from palladion import files

    try:
        return files.found(file, site)
    except TypeError:
        raise TypeError(f"{what} is a file's path, not {type(file).__name__}") from None
    except files.FileUnread as e:
        raise FileNotFoundError(f"{what}: {e}") from None


@functools.lru_cache(maxsize=64)
def _asked(text: str) -> tuple[str, ...]:
    """The files a Slang text names, as paths; the engine's own module aside."""
    out = []
    for m in _TOKENS.finditer(text):
        if m["named"] is None:
            continue
        name, quoted = _NAME.search(m["named"])["name"], re.search(r'["<]', m["named"])
        if quoted:
            out.append(name if name.endswith((".slang", ".slangh", ".h", ".hlsl")) else name + ".slang")
        elif not name.startswith("palladion."):
            path = name.replace(".", "/") + ".slang"
            out += [path, path.replace("_", "-")] if "_" in path else [path]  # Slang looks for both
    return tuple(out)


def closure(path: Path) -> tuple[tuple[str, str], ...]:
    """The file at `path`, then every file it names and those name in turn, by path: pairs of a path as an import
    finds it, from the first file's directory, and the text. A file that is not there is the compiler's to name, at its
    line."""
    read[str(path)] = None
    root = path.parent
    texts, todo = {}, [PurePosixPath(path.name)]
    while todo:
        at = todo.pop()
        if at in texts:
            continue
        try:
            texts[at] = (root / at).read_text(encoding="utf-8")
        except UnicodeDecodeError as e:
            raise ValueError(f"{str(root / at)!r} is not a text in UTF-8 ({e.reason})") from None
        for name in _asked(texts[at]):
            for near in dict.fromkeys((at.parent, PurePosixPath("."))):  # beside the file that names it, then from the first
                there = PurePosixPath(os.path.normpath(near / name))
                if not (root / there).is_file():
                    continue
                if there.is_absolute() or there.parts[0] == "..":
                    raise ValueError(f"{str(root / at)!r} names {name!r}, which lies outside {str(root)!r}: a shader's "
                                     "files lie beside its first one or in directories there")
                todo.append(there)
                break
    first, *rest = texts.items()
    return tuple((str(p), text) for p, text in (first, *sorted(rest, key=lambda x: str(x[0]).encode())))


def pixels(path: Path, what: str) -> np.ndarray:
    """A picture's file as height by width by 4 bytes of encoded sRGB and straight alpha. One picture in many places of a
    script is decoded once."""
    s = path.stat()
    return _decoded(path, s.st_mtime_ns, s.st_size, what)


@functools.lru_cache(maxsize=16)
def _decoded(path: Path, _changed: int, _size: int, what: str) -> np.ndarray:
    return decoded(path, what)


# The toolchain's own ffmpeg, whose arithmetic these flags fix, so that every machine builds the same package.
_ASKED = ("-frames:v", "1", "-sws_flags", "accurate_rnd+full_chroma_int+full_chroma_inp+bitexact", "-pix_fmt", "rgba",
          "-c:v", "pam", "-f", "image2pipe", "-")


def decoded(file: Path | bytes, what: str, ending: str | None = None) -> np.ndarray:
    """A picture's file as `pixels` gives it, or its bytes, where it lies in another file. ffmpeg knows some kinds (TGA, TIFF,
    EXR) by the name alone: `ending` is the name's, ".tga", where the file has another.

    ffmpeg takes 0.15 s for a picture 2000 pixels wide, at every edit of a script that has one. So the pixels are kept
    between runs (palladion/results), by all that they follow from: the bytes, that ending, which ffmpeg it is, and this
    module's text."""
    from palladion import results

    if (program := shutil.which("ffmpeg")) is None:
        raise FileNotFoundError(f"{what}: a picture's file is read by ffmpeg, which is not on the path; tools/env puts it "
                                "there")
    if isinstance(file, Path):  # read once: its author may save it at any moment
        file, ending = file.read_bytes(), file.suffix if ending is None else ending
    s = os.stat(program := os.path.realpath(program))
    key = (hashlib.sha256(file).digest(), ending, program, s.st_size, s.st_mtime_ns, _itself())
    return results.by_content("pictures", hashlib.sha256(repr(key).encode()).hexdigest(), lambda: _by_ffmpeg(program, file, what, ending))


@functools.cache
def _itself() -> bytes:
    return hashlib.sha256(Path(__file__).read_bytes()).digest()


def _by_ffmpeg(program: str, data: bytes, what: str, ending: str | None) -> np.ndarray:
    with tempfile.TemporaryDirectory() if ending is not None else contextlib.nullcontext() as d:
        asked = "pipe:0"
        if d is not None:
            (named := Path(d) / f"image{ending}").write_bytes(data)
            asked, data = f"file:{named}", b""
        run = subprocess.run([program, "-v", "error", "-i", asked, *_ASKED], input=data, capture_output=True, check=False)
    head, end, rows = run.stdout.partition(b"ENDHDR\n")
    size = dict(line.split(b" ", 1) for line in head.splitlines() if b" " in line)
    if run.returncode or not end:
        why = run.stderr.decode(errors="replace").strip().splitlines()
        raise ValueError(f"{what} is not a picture ffmpeg reads" + (f": {why[-1]}" if why else ""))
    return checked(np.frombuffer(rows, np.uint8).reshape(int(size[b"HEIGHT"]), int(size[b"WIDTH"]), 4), what)


def table(got: np.ndarray, what: str) -> np.ndarray:
    """An array that is no picture but a table of numbers, height by width by 1 to 4, as a texture holds it: floats of 16 bits as
    they are, any other number as a float of 32."""
    if got.dtype.kind not in "iuf" or got.ndim != 3 or not 1 <= got.shape[2] <= 4 or not got.size:
        raise ValueError(f"{what}: a table is height by width by 1 to 4 numbers, not {got.shape} of {got.dtype}")
    if max(got.shape[:2]) > LARGEST:
        raise ValueError(f"{what}: {got.shape[1]} x {got.shape[0]} numbers; a side has at most {LARGEST}, so fold a longer one into rows")
    with np.errstate(over="ignore"):
        out = got if got.dtype == np.float16 else got.astype(np.float32)
    if not np.isfinite(out).all():
        raise ValueError(f"{what}: it holds a number that is none, or infinite, or too large for 32 bits")
    if got.dtype.kind in "iu" and (out.astype(np.float64) != got).any():
        raise ValueError(f"{what}: it holds whole numbers above 16,777,216, which a float of 32 bits rounds; split each in two")
    return out


def checked(got: np.ndarray, what: str) -> np.ndarray:
    if got.dtype != np.uint8 or got.ndim != 3 or got.shape[2] not in (3, 4) or not got.size:
        raise ValueError(f"{what}: a picture's array is height by width by 3 or 4 of uint8, not {got.shape} of {got.dtype}; "
                         "an array of floats is a table of numbers")
    if max(got.shape[:2]) > LARGEST:
        raise ValueError(f"{what}: {got.shape[1]} x {got.shape[0]} texels; a side has at most {LARGEST}")
    if got.shape[2] == 3:
        got = np.dstack((got, np.full(got.shape[:2], 255, np.uint8)))
    out = np.array(got, order="C")  # the array may change after this line
    out.flags.writeable = False
    return out
