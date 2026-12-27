"""Makes the folder on the machine ready: the environment, the programs at their commits, the models' files by their hash.

    python3 setup.py <root> [--from <folder> ...] [model ...]

Each step that is done is passed over, and a file that was cut off goes on where it stopped, so it may simply be run
again. ``--from`` names folders that may hold some of the files already: one of the right size is copied, and checked
like a download. Without models named, all of them.
"""

from __future__ import annotations

import argparse
import concurrent.futures
import hashlib
import os
import platform
import shutil
import subprocess
import tarfile
import time
import urllib.error
import urllib.request
from pathlib import Path

from weights import FILES, MODELS, PROGRAMS, PYTHON, UV, File

HERE = Path(__file__).resolve().parent


def say(*words) -> None:
    print(*words, flush=True)


def run(*command, **more) -> None:
    if subprocess.run([str(c) for c in command], **more).returncode:
        raise SystemExit(f"failed: {' '.join(map(str, command))[:300]}")


def digest(path: Path) -> str:
    out = hashlib.sha256()
    with open(path, "rb") as f:
        while part := f.read(1 << 22):
            out.update(part)
    return out.hexdigest()


def download(url: str, part: Path, size: int | None = None) -> None:
    for attempt in range(8):
        there = part.stat().st_size if part.exists() else 0
        if size is not None and there >= size:
            return
        request = urllib.request.Request(url, headers={"User-Agent": "curl/8", **({"Range": f"bytes={there}-"} if there else {})})
        try:
            with urllib.request.urlopen(request, timeout=60) as reply, open(part, "ab" if reply.status == 206 else "wb") as out:
                shutil.copyfileobj(reply, out, 1 << 20)
            if size is None or part.stat().st_size >= size:
                return
        except (urllib.error.URLError, OSError) as e:
            say(f"  {part.name}: {e}; again")
            time.sleep(2 ** attempt / 2)
    raise SystemExit(f"could not download {url}")


def bring(root: Path, name: str, f: File, others: list[Path]) -> None:
    at = root / f.place
    mark = at.with_name(at.name + ".checked")
    if mark.exists() and at.exists() and at.stat().st_size == f.size and mark.read_text() == f.sha256:
        return
    at.parent.mkdir(parents=True, exist_ok=True)
    part = at.with_name(at.name + ".part")
    began = time.time()
    if not at.exists():
        found = next((p for o in others for p in o.rglob(at.name) if p.is_file() and p.stat().st_size == f.size), None)
        if found is not None:
            shutil.copyfile(found, part)
        else:
            download(f.url, part, f.size)
        os.replace(part, at)
    if (got := digest(at)) != f.sha256:
        at.unlink()
        raise SystemExit(f"{name}: its hash is {got}, not {f.sha256}; it was taken away again")
    mark.write_text(f.sha256)
    say(f"{name}: {f.size / 1e9:.2f} GB in {time.time() - began:.0f} s ({f.licence})")


def uv(root: Path) -> str:
    if there := shutil.which("uv"):
        return there
    at = root / "tools/uv"
    if not at.exists():
        if platform.machine() not in UV:
            raise SystemExit(f"no uv here, and none is known for {platform.machine()}: install it (docs.astral.sh/uv)")
        url, sha = UV[platform.machine()]
        at.parent.mkdir(exist_ok=True)
        archive = at.with_name("uv.tar.gz")
        archive.unlink(missing_ok=True)
        download(url, archive)
        if digest(archive) != sha:
            raise SystemExit("uv arrived broken")
        with tarfile.open(archive) as tar:
            member = next(m for m in tar if m.name.endswith("/uv") and m.isreg())
            with open(part := at.with_name("uv.part"), "wb") as out:
                shutil.copyfileobj(tar.extractfile(member), out)
        part.chmod(0o755)
        os.replace(part, at)
        archive.unlink()
    return str(at)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("root", type=Path)
    parser.add_argument("--from", dest="others", action="append", default=[], type=Path)
    parser.add_argument("models", nargs="*")
    a = parser.parse_intermixed_args()  # models may stand after --from
    if unknown := set(a.models) - set(MODELS):
        raise SystemExit(f"no model {', '.join(sorted(unknown))}: there are {', '.join(MODELS)}")
    root = a.root.expanduser().resolve()
    root.mkdir(parents=True, exist_ok=True)
    models = [MODELS[m] for m in a.models or MODELS]

    for p in dict.fromkeys(PROGRAMS[m.program] for m in models):
        at, mark = root / p.folder, root / p.folder / ".palladion"
        if mark.exists() and mark.read_text() == p.commit:
            continue
        at.mkdir(exist_ok=True)
        if not (at / ".git").exists():
            run("git", "init", "-q", at)
        run("git", "-C", at, "fetch", "-q", "--depth", "1", p.url, p.commit)
        run("git", "-C", at, "checkout", "-q", "--force", p.commit)
        mark.write_text(p.commit)
        say(f"{p.folder}: {p.url} at {p.commit[:10]} ({p.licence})")

    wanted, mark = HERE / "requirements.txt", root / "venv/.palladion"
    if not mark.exists() or mark.read_text() != digest(wanted):
        began, tool = time.time(), uv(root)
        env = {**os.environ, "UV_PYTHON_INSTALL_DIR": str(root / "tools/python"), "UV_CACHE_DIR": str(root / "tools/cache")}
        if not (root / "venv/bin/python").exists():
            run(tool, "venv", "-q", "--no-config", "--python", PYTHON, root / "venv", env=env)
        run(tool, "pip", "install", "-q", "--no-config", "--python", root / "venv/bin/python", "-r", wanted, env=env)
        mark.write_text(digest(wanted))
        shutil.rmtree(root / "tools/cache", ignore_errors=True)
        say(f"the environment in {time.time() - began:.0f} s")

    names = dict.fromkeys(n for m in models for n in m.files)
    needs = sum(FILES[n].size for n in names if not (root / FILES[n].place).exists())
    if (free := shutil.disk_usage(root).free) < needs * 1.1:
        raise SystemExit(f"{needs / 1e9:.0f} GB are to come and {free / 1e9:.0f} GB are free")
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        for done in [pool.submit(bring, root, n, FILES[n], [o.expanduser() for o in a.others]) for n in names]:
            done.result()
    run(root / "venv/bin/python", "-c", "import torch; print('torch', torch.__version__, 'sees', torch.cuda.device_count(), 'card(s)')")
    say("ready")


if __name__ == "__main__":
    main()
