# films

Whole narrated videos, each `films/<name>/film.py`, made by agents who had the public guide, the docstrings and a
commission (`docs/doperpowers/plans/2026-12-05-p1-c10-integration-videos.md`). `SUPPORTED` lists those the gate's
`films` job makes on every landing, so that a film that was finished once stays one.

- `commission.md` is what the author was given. `draft/` is the first complete version, kept before any review tool ran
  on it, with the commit it was built on. It is evidence for C8 and is never edited.
- `*.lock/` binds the speech. The recordings are in the blob store, named in `ci/blobs/c10.json`.
- What else a film reads and is no text (paintings, sounds, typefaces) is in the store and in `c10.json` too, never in git.
  `tools/env python3 films/lay.py` puts it at its paths before you draw a film. `--drafts` does that for the large files
  of the drafts, which `ci/blobs/c10-drafts.json` names. Git sees neither. To add or change some, from the film's folder:
  `for f in art/*.png; do ../../tools/gate blobs add ci/blobs/c10.json "<film>%${f//\//%}" $f; done`. A file that `lay.py`
  put there is read-only: put a new one in its place.
- `pictures.png` is the film as somebody last looked at it, a picture each ten seconds. The job fails when the film looks
  different now. If that is wanted, look at the new sheet, then run `films/check.py --keep`.
- The words after a film's name in `SUPPORTED` are options that its command needs. `stills` is one of the check's own: as a
  video the film would hold the card for an hour or more, so the job builds and lints all its scenes and draws a picture
  each ten seconds of every scene, and its last, for `pictures.png`. Painted or lit pictures make that sheet 8 to 10 MB,
  so it is in the store like the paintings: after `--keep` add it as above. `linux` leaves a film out on the Mac.
- A film that was changed while the engine was built for it shows that it still works, and proves nothing about new ones.

Each film's finished video; with `--preset master-4k` in place of the size it is 4K, which takes the heavy ones hours:

    tools/env python3 films/unit_circle/film.py --encode --preset master-4k --out <dir>
    tools/env python3 films/light_in_lumps/film.py --encode --size 1920x1080 --out <dir>
    tools/env python3 films/disc_method/film.py --encode --size 1920x1080 --shutter-angle 180 --out <dir>
