"""Puts the pictures, sounds and typefaces of the films where their scripts read them, out of the blob store.

    tools/env python3 films/lay.py [--drafts] [FILM ...]

ci/blobs/c10.json names them: `<film>%art%girl.png` is films/<film>/art/girl.png, as a blob's name has no slash. A name
without a % is speech or a clip, which a film's lock finds in the store itself. The large files of the drafts are in
c10-drafts.json, which no job reads (--drafts). Each comes as a hard link, so it takes no room and can't be written to; a
symbolic link would not do, since a file that lies outside its film's project is refused. A film whose files changed asks
for this again. A file of yours, one that can be written to, stays, and is told of if it is another than the store's.
"""
import argparse
import json
import os
from pathlib import Path
import shutil
import sys

HERE = Path(__file__).resolve().parent


def lay(films=(), manifest="c10.json"):
    """How many files the films have from the store (all films, where none is named); what is missing or in the way ends it."""
    from palladion_materializer.blobstore.local import BlobStore
    store, count, wrong = BlobStore.default(), 0, []
    for b in json.loads((HERE.parent/"ci/blobs"/manifest).read_text())["blobs"]:
        film, *rest = b["name"].split("%")
        if not rest or films and film not in films:
            continue
        blob, file = store.path(b["blob"]), HERE.joinpath(film, *rest)
        count += 1
        if not blob.is_file():
            wrong.append(f"{file.relative_to(HERE)}: the blob store {store.root} has no {b['blob']}")
        elif not file.exists() or not same(file, blob):
            if file.exists() and os.stat(file).st_mode & 0o222:
                wrong.append(f"{file.relative_to(HERE)} is yours and another than the store's: keep it (films/README.md) or move it away")
                continue
            file.parent.mkdir(parents=True, exist_ok=True)
            file.unlink(missing_ok=True)
            try:
                os.link(blob, file)
            except OSError:  # the store is on another disk
                shutil.copyfile(blob, file)
                file.chmod(0o444)
    if wrong:
        sys.exit("\n".join(wrong))
    return count


def same(file, blob):
    return os.path.samefile(file, blob) or file.stat().st_size == blob.stat().st_size and file.read_bytes() == blob.read_bytes()


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--drafts", action="store_true", help="the first versions' files, in films/<film>/draft/")
    p.add_argument("films", nargs="*")
    a = p.parse_args()
    print(f"{lay(a.films, 'c10-drafts.json' if a.drafts else 'c10.json')} files are in their places")
