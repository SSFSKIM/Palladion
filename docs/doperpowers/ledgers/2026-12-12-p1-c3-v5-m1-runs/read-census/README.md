# read-census: head 1's per-updater split and the pins records (V10 for C3, 2026-12-14)

`read-census.record` is this directory's account of runs 1 to 6. The files below were added on 2026-12-14. Each is
either a run of scenes through the pinned release (Manim CE 0.20.1, 30 fps, the raster stubbed, on palladion-cpu)
or a summary of one. Scene counts give distinct scenes first (copies.py's union of rules (i) and (ii), the latest
copy kept), then files counted with their copies. Hashes are sha256, first 16 hex digits.

- `held4-split-updaters.out` (4e92498cb4d570af): the four-way split per updater site, files counted with their
  copies. It is a run, not a compile through the SDK: each core scene goes through the release with head 1's
  deciders mirrored on Manim objects (`python/palladion/animation/updaters.py` at 1716b4b70). Made by
  held4_split.py (082357296aef0d67) from held4.jsonl (7a7cd2d17e832a00) and updrow.jsonl (5d44aed135a9e4b1).
- `held4-split-updaters-distinct.out` (00eeeb362c7e1a64): the same split over the 432 distinct core scenes
  (`KEEP=copies.json`, c0d7704d31e7fda9).
- `pins-events-summary.out` (7e282e88abfd9f7e): the first pins pass under PINS2, a run of the 26 pick units with
  reads5.py at 5400402a. Its record is pins-events.jsonl (c161ad43c287a569). Row 1 at N lost every pin to the "row
  1 without a real interpolate" filter.
- `pins-n-summary.out` (0e92954e2b4593e8): the rerun of the same units with reads5.py at 36f9502b, the row-1 filter
  of `reads5-n-filter.diff`. Its record is pins-n.jsonl (771ca9669e7aca31). Both summaries are made by
  pins_events_summary.py (ab0073aecfdb49a7), which reproduces the first pass's summary byte for byte.
  - Row 1 at N is pinned for `.animate`, FadeIn, Indicate and Create, each in a distinct scene. MoveAlongPath at N
    is pinned only in a copy (0 distinct [1 file]).
  - Every other cell keeps its line count.
  - The 4 reads that left "1|C|Create" (112 to 108) are S28_TheBanksChair's NumberLine `get_start` reads at frame
    392, the Create play's first frame, where the clip's interpolate at progress 0 left the member as it was. The
    widened filter, which applies at every phase, now admits them as pin candidates. The cell's three lines
    (PIN_N=3) now come from frames 392, 392 and 393 instead of 393, 393 and 394, all of them a match.
- `read_versions_events.out` (14e0e449c3f5b6be): a run of read_versions.py's toy scenes, one per table row, through
  the release, with each pinned read's last and next event (read_versions_events.py, c79748736adfead4).
- `toy16-scenes.py`, `toy16-pincells.json` and `toy16-control.jsonl` (4bc81cf64511aa98): the control for row 1
  at N, a run at reads5.py 36f9502b. It ran with `PINS2=1 PIN_N=3 PTSROW=1 R25=1 REL=1 WATCH_CAP=200`.
  - N1 pins `.animate` at N (frame 6) and Indicate at N (frame 18), but not Create: N1 reads the circle by fill
    opacity, which Create does not write.
  - N2 reads the circle by its points and pins all three N cells: frames 6, 12 and 18.
  - Every pin is a match with an interpolate event at its own frame.
- `reads5-n-filter.diff` (93b2df750f9e210f): reads5.py 5400402a to 36f9502b. A row-1 read whose clip's interpolate
  at k left the member as it was now counts on the play's first frame at progress 0.
