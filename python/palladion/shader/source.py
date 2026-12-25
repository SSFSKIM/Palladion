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


def found(file, what: str, directory) -> Path:
    """`file` as an author names it: from the directory of the script that names it."""
    try:
        path = Path(os.fspath(file)).expanduser()
    except TypeError:
        raise TypeError(f"{what} is a file's path, not {type(file).__name__}") from None
    path = Path(os.path.normpath(directory / path))
    if not path.is_file():
        raise FileNotFoundError(f"{what}: there is no file {str(path)!r}")
    return path


def _asked(text: str) -> list[str]:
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
    return out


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


def decoded(file: Path | bytes, what: str, ending: str | None = None, digest: str | None = None) -> np.ndarray:
    """A picture's file as `pixels` gives it, or its bytes, where it lies in another file. ffmpeg knows some kinds (TGA, TIFF,
    EXR) by the name alone: `ending` is the name's, ".tga", where the file has another. `digest`: the bytes' SHA-256 in hex,
    where it is known.

    ffmpeg takes 0.15 s for a picture 2000 pixels wide, at every edit of a script that has one. So the pixels are kept
    between runs (palladion/results), by all that they follow from: the bytes, that ending, and which ffmpeg it is."""
    from palladion import results

    if (program := shutil.which("ffmpeg")) is None:
        raise FileNotFoundError(f"{what}: a picture's file is read by ffmpeg, which is not on the path; tools/env puts it "
                                "there")
    if isinstance(file, Path) and ending is None:
        ending = file.suffix
    if digest is None:
        digest = hashlib.sha256(file.read_bytes() if isinstance(file, Path) else file).hexdigest()
    s = os.stat(program := os.path.realpath(program))
    key = hashlib.sha256(repr((digest, ending, _ASKED, program, s.st_size, s.st_mtime_ns)).encode()).hexdigest()
    return results.by_content("sdk.picture", key, lambda: _by_ffmpeg(program, file, what, ending))


def _by_ffmpeg(program: str, file: Path | bytes, what: str, ending: str | None) -> np.ndarray:
    data = file.read_bytes() if isinstance(file, Path) else file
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


def checked(got: np.ndarray, what: str) -> np.ndarray:
    if got.dtype != np.uint8 or got.ndim != 3 or got.shape[2] not in (3, 4) or not got.size:
        raise ValueError(f"{what}: a picture's array is height by width by 3 or 4 of uint8, not {got.shape} of {got.dtype}; "
                         "a table of other numbers is a ShaderTexture's to make")
    if max(got.shape[:2]) > LARGEST:
        raise ValueError(f"{what}: {got.shape[1]} x {got.shape[0]} texels; a side has at most {LARGEST}")
    if got.shape[2] == 3:
        got = np.dstack((got, np.full(got.shape[:2], 255, np.uint8)))
    out = np.array(got, order="C")  # the array may change after this line
    out.flags.writeable = False
    return out
