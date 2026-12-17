# The morph run of the 793 [1032] exact-pass scenes (a run of the mirror)

Scenes rerun: 793 [1032]; no record: 0; not run: 0; admission verdict no longer builds on exact: 0. In this run, still pass lowering: 605 [801]; and the lag PR too: 589 [783].

Morphs seen: 1596; gated (a faded-copy pair): 732 morphs, 14323 pairs.

**Refused by any of P1-P4: 0 [0]**; of the still-pass 605 [801]: 0 [0], leaving 605 [801]; of the 589 [783] that pass the lag PR too: 0 [0], leaving 589 [783].

| refusal | scenes [files] | plays | main wrong | main right | unsplit | of still-pass | of still + lag PR |
|---|---|---|---|---|---|---|---|
| P1 | 0 [0] | 0 | 0 [0] (0 plays) | 0 [0] (0) | 0 [0] (0) | 0 [0] | 0 [0] |
| P2 | 0 [0] | 0 | 0 [0] (0 plays) | 0 [0] (0) | 0 [0] (0) | 0 [0] | 0 [0] |
| P3 | 0 [0] | 0 | 0 [0] (0 plays) | 0 [0] (0) | 0 [0] (0) | 0 [0] | 0 [0] |
| P4 | 0 [0] | 0 | 0 [0] (0 plays) | 0 [0] (0) | 0 [0] (0) | 0 [0] | 0 [0] |

Scenes split: wrong if any fire is main wrong, else unsplit if any is, else right. Plays beyond 50 a scene are counted, their sites not kept.

**P3 and P4 are a measured floor.** CE freezes a Wait with no time-based updater anywhere (scene.py:423-434), so a non-time-based updater does not run there and the mirror never sees its write. Frozen Waits carrying a non-time-based updater (not suspended): **4 [7]**, 54 Waits (80 mobjects with such updaters, summed over them); frozen Waits of any kind: 761 [987], 8217 Waits.

Rates of gated morphs (a library name by identity, else `other:` and its name): smooth 732.

Hook errors (counted, never raised): none.

Every fire site kept:

