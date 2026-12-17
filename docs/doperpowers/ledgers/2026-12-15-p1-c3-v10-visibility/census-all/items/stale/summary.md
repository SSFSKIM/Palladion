# The stale-at-play run of the 793 [1032] exact-pass scenes (a run of the mirror)

Scenes rerun: 793 [1032]; no record: 0; not run: 0; admission verdict no longer builds on exact: 0. Plays: 21239; plays probed (some animated member has updaters): 5; subject rows: 6 (6 kept, 400 a scene at most); members given updaters only at begin (not probed): 0.

**OFF-LIST-STALE: 1 [3]**, 2 subject-plays (never added 1 [3], removed 0 [0]). Of builds today (589 [783]): 1 [3]; outside it: 0 [0].

| scope | stale | fresh | chain | unmeasured: outside write | unmeasured: NaN in points | unmeasured: other |
|---|---|---|---|---|---|---|
| off-list (never added or removed) | 1 [3], 2 rows | 1 [1], 2 rows | 0 [0], 0 rows | 0 [0], 0 rows | 0 [0], 0 rows | 0 [0], 0 rows |
| never added | 1 [3], 2 rows | 1 [1], 2 rows | 0 [0], 0 rows | 0 [0], 0 rows | 0 [0], 0 rows | 0 [0], 0 rows |
| removed | 0 [0], 0 rows | 0 [0], 0 rows | 0 [0], 0 rows | 0 [0], 0 rows | 0 [0], 0 rows | 0 [0], 0 rows |
| on the list | 0 [0], 0 rows | 2 [2], 2 rows | 0 [0], 0 rows | 0 [0], 0 rows | 0 [0], 0 rows | 0 [0], 0 rows |
| every subject | 1 [3], 2 rows | 3 [3], 4 rows | 0 [0], 0 rows | 0 [0], 0 rows | 0 [0], 0 rows | 0 [0], 0 rows |

Scenes count where any row of that kind is; chain: the updater read another off-list object with updaters of its own, whose order one update here may resolve differently; unmeasured outside write: the updater wrote outside its object (another scene object or a ValueTracker), and every later subject of that play is unmeasured.

- off-list (never added or removed): fresh in points but paint differs: 0 [0].
- every subject: fresh in points but paint differs: 0 [0].
- off-list (never added or removed), stale, builds today 1 [3], not 0 [0].
- every subject, stale, builds today 1 [3], not 0 [0].

Stale plays above 0.05 units (2 subject-plays; off-list first):

- `ap1-u2c05-friction-springs|patch/2026-11-03-t195/scenes.py|S13_TwoKindsOfForce` (builds today) play 5 frame 140 patch/2026-11-03-t195/scenes.py:2835: FadeIn on Dot, never added, 6.32 units (854 px)
- `ap1-u2c05-friction-springs|patch/2026-11-03-t195/scenes.py|S13_TwoKindsOfForce` (builds today) play 5 frame 140 patch/2026-11-03-t195/scenes.py:2835: FadeIn on Dot, never added, 1.05 units (142 px)

Hook errors (counted, never raised): none.
