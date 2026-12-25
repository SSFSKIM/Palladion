# films

Whole narrated videos, each `films/<name>/film.py`, made by agents who had the public guide, the docstrings and a
commission (`docs/doperpowers/plans/2026-12-05-p1-c10-integration-videos.md`). `SUPPORTED` lists those the gate's
`films` job makes on every landing, so that a film that was finished once stays one.

- `commission.md` is what the author was given. `draft/` is the first complete version, kept before any review tool ran
  on it, with the commit it was built on. It is evidence for C8 and is never edited.
- `*.lock/` binds the speech. The recordings are in the blob store, named in `ci/blobs/c10.json`.
- `pictures.png` is the film as somebody last looked at it, a picture each ten seconds. The job fails when the film looks
  different now. If that is wanted, look at the new sheet, then run `films/check.py --keep`.
- A film that was changed while the engine was built for it shows that it still works, and proves nothing about new ones.

    tools/env python3 films/unit_circle/film.py --encode --preset master-4k --out <dir>
