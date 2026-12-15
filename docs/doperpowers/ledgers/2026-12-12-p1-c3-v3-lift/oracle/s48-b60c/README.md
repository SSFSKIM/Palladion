# The 48-case check at the landed thirty-first (V10 for C3, 2026-12-15)

V3's stage-C rows (`s48.txt`, 46 recorded cases on both routes) and the two hand cases, per frame. The head is main
b60c79f4b2afe792c97d384d2b0f03a6495f7ad6 (the landed thirty-first, synced with `tools/on --commit`, pld-ir rebuilt
there), and trunk f6c5ee23c is unchanged; each is set against the pinned Manim. The run was on palladion-cpu,
13:11:02Z–13:11:20Z, at load 45.1 and nice 10. `s48-b60c.sh` drove it and `abc.md` is the table: (a) introduced, (b)
fixed, (c) wrong at both.

- **Unchanged from ffe021f9c.** `abc.md` is byte-identical to the table at ffe021f9c (sha256 4945c1c8…), and so is
  the head's per-case record `head.json` (sha256 61e8ef1f…, not committed, 755 kB). The release record (`rel.json`,
  4ae33fd0…) and the trunk record (`trunk.json`, 25560dc3…) are not committed either. The thirty-first changes none
  of these 48 cases: (a) introduced is 0 everywhere, and 24 of 48 are equal.
- **own0855 does not share the eight's cause.** The eight were each a single 29-frame span introduced at the head
  where a play begins (at f8bf543a1), and V3's fix cleared them by ffe021f9c. own0855 is wrong on frames 0–151 at
  every head since (152 frames), and trunk refuses it. Every one of its wrong frames is a presence difference at a
  frame where the release's record has an unnamed entry ('?'):
  - 119 frames: the head draws x0 where the release draws '?'.
  - 30 frames (62–91): the head also draws x3.
  - 3 frames (30–32): the head lacks the release's a5'.

  x0 is a Triangle that the first play ReplacementTransforms into g0, a group of one Star. Transform aligns x0's
  family to the group's, so the release then draws a member of x0 that the recorder cannot name. The head names that
  member x0 (`a1.morph`, `a8.morph`, then x0 itself). Frames 152–181, after x0 has been replaced by t1, match. The
  likely reading is the release recorder's naming of an aligned family, not a drawing difference, but this run does
  not prove it. The 3 frames at a5' (a FadeTransform target copy) are a separate small difference.

  **Open note (C3, 2026-12-15).** Not chased now: trunk refuses the scene, so no picture is wrong today. It reopens
  when the alignment port reaches a ReplacementTransform into a group, since that port is what would admit
  own0855. At that point, check the recorder's naming against the drawn picture before calling any of these frames
  wrong.

The hand cases' release, head and trunk records are committed. `fade21m.py`, `abc48.py` and `cmp21_lib.py` are the
comparison scripts. The hand cases also need the oracle harness's `release.py`, `adapter.py`, `run.py` and
`grammar.py`, which are not copied here.
