# Copies facts on the 793 [1,032] exact-pass scenes (copies facts recorder, CE-side; no SDK head)

A run of the mirror: CE 0.20.1's facts inside Scene.play, recorded by cp_hooks.py. copies facts recorder, CE-side; no SDK head. Counts are measured (census mirror): distinct scenes first, files in brackets. No refusal is counted; V5's named head decides on these records. The 605 and 589 are lists/s605.jsonl and lists/s589.jsonl.

Scenes run: 793 [1,032]; no record: 0; not run: 0; scenes ending in an error: 0. Plays: 21239; plays over a carrier (a family member of a leaf's mobject or target with updaters): 5 in 4 [6] | 4 [6] | 4 [6]. Forked probes: 40.

## The three CE comparisons of each play over a carrier

"All frames": the play stepped as written against the same play with every mobject its animations hold suspended (1e-6, NaN-equal). "First": the first frame as written against the first frame with the copies stripped of updaters and every rate forced to 0. "Stripped": against the copies stripped, rates as written.

Plays where all frames differ: in 2 [4] | 2 [4] | 2 [4].

| all frames | first | stripped | plays | scenes [files] | of the 605 | of the 589 |
|---|---|---|---|---|---|---|
| differs | differs | differs | 3 | 2 [4] | 2 [4] | 2 [4] |
| equal | equal | equal | 2 | 2 [2] | 2 [2] | 2 [2] |

## Leaf classes in plays over a carrier

Nearest Manim class along the MRO, and whether the leaf's own class is Manim's or the scene's (top 40 by scenes).

| nearest Manim class | defined in | leaves | scenes [files] | of the 605 | of the 589 | scenes with a play whose frames differ |
|---|---|---|---|---|---|---|
| FadeIn | library | 6 | 2 [4] | 2 [4] | 2 [4] | 2 [4] |
| FadeOut | library | 44 | 2 [2] | 2 [2] | 2 [2] | 0 [0] |

Leaf classes the scenes define themselves:

| class | nearest Manim class | leaves | scenes [files] | of the 605 | of the 589 | scenes with a play whose frames differ |
|---|---|---|---|---|---|---|
| none | | | | | | |

## Constructor arguments that differ from their defaults, on leaves in plays over a carrier

Channels per argument are a static reading of CE 0.20.1's classes (cp_hooks.py's _CP_ARG_CH; "unknown" where not listed).

| argument | channels | leaves | scenes [files] | of the 605 | of the 589 |
|---|---|---|---|---|---|
| scale | shape | 4 | 2 [4] | 2 [4] | 2 [4] |

Leaves whose differing arguments write a channel the carriers' own updaters write (a carrier's shape write counts as a translation write too): in 0 [0] | 0 [0] | 0 [0]; of those, with a play whose frames differ: 0 [0].

| nearest Manim class | arguments | overlap | leaves | scenes [files] | of the 605 | of the 589 | frames differ | stripped first differs |
|---|---|---|---|---|---|---|---|---|
| none | | | | | | | | |

## Plays over a carrier that last one frame on Manim's clock (len(arange(0, duration, 1/fps)) <= 1)

Rate facts over every leaf and enclosing group.

| rate facts | first | stripped | plays | scenes [files] | of the 605 | of the 589 |
|---|---|---|---|---|---|---|
| none | | | | | | |

## Carriers on leaves in plays over a carrier

Counted once per leaf they sit under. Kinds: always (Manim's always helpers or the .always builder), number (a DecimalNumber's updater), stepped (any other); writes: the channels its own updaters write at dt 0.

| kinds | in | state | drawn | writes | carriers | scenes [files] | of the 605 | of the 589 |
|---|---|---|---|---|---|---|---|---|
| stepped | mobject | live | off scene | translation | 4 | 2 [4] | 2 [4] | 2 [4] |
| stepped | mobject | live | on scene | nothing | 2 | 2 [2] | 2 [2] | 2 [2] |

## Resumes whose own updaters move the object

At each resume_updating (explicit, or from Animation.finish): per channel, constant (its value does not change when every other scene object and ValueTracker is shifted) or follows; whether the object stays in the scene.

| when | caller | constant | follows | after | rows | scenes [files] | of the 605 | of the 589 |
|---|---|---|---|---|---|---|---|---|
| in a play | library | constant none | follows points | stays | 2 | 1 [1] | 1 [1] | 1 [1] |

## An author's stops of updaters (clear_updaters, remove_updater, suspend_updating)

Checked at each later play entry, play end and the scene's end while the object is drawn other than in a play of its own: whether the stopped updaters would move it, the channels they follow, and whether a later-attached updater writes the channels they wrote.

| how | drawn | stopped updaters | follows | later | stops | scenes [files] | of the 605 | of the 589 |
|---|---|---|---|---|---|---|---|---|
| clear_updaters | drawn | still | follows points | no later updater | 2 | 2 [3] | 1 [2] | 1 [2] |

## Bounds

Per scene, cp_hooks.py keeps at most 1000 play facts, resume rows and stops. Scenes past the cap: none. A scene past a cap can add plays, rows or stops to its own rows only, never a scene to a count. Unmeasured comparisons (above) can each move one play between rows.

Hook errors (counted, never raised): none.

## Each scene with a play over a carrier, a resume row or a stop

- `ap1-u2c05-friction-springs|patch/2026-11-03-t195/scenes.py|S13_TwoKindsOfForce` (3 files; 589):
  - play 6 at patch/2026-11-03-t195/scenes.py:2835, 18 frames: all frames differs (max 6.3), first differs (max 6.3), stripped differs (max 6.3); leaves: FadeIn, library, rate smooth, args scale=0.4 [shape], overlap none, carriers Dot stepped live off scene in mobject writes translation (x2)
- `apchem-u4c05-redox-half-reactions|repair/scenes.py|S10_YourTurn` (2 files; 589):
  - stop clear_updaters at repair/scenes.py:1117 (play 28): VGroup stepped, drawn, the stopped updaters leave it still, follow points, write points, no later updater; checks 1
- `calcab-u6c04-evaluating-integrals|scenes.py|S07_SineArch` (1 file; not in the 605):
  - stop clear_updaters at scenes.py:861 (play 35): Dot stepped, drawn, the stopped updaters leave it still, follow points, write points, no later updater; checks 3
- `linalg-u3c01-orthogonality|scenes.py|S05_RankOneExample` (1 file; 589):
  - play 26 at style.py:66, 24 frames: all frames equal, first equal, stripped equal; leaves: FadeOut, library, rate smooth, args none, overlap none, carriers ValueTracker stepped live on scene in mobject writes none; FadeOut, library, rate smooth, args none, overlap none, carriers none (x17)
- `linalg-u3c01-orthogonality|scenes.py|S11_Example3D` (1 file; 589):
  - play 32 at style.py:66, 24 frames: all frames equal, first equal, stripped equal; leaves: FadeOut, library, rate smooth, args none, overlap none, carriers ValueTracker stepped live on scene in mobject writes none; FadeOut, library, rate smooth, args none, overlap none, carriers none (x25)
- `pilot-spec2-fable-u2c01-systems-cm-fbds|scenes.py|S03_TwoParticleCM` (1 file; 589):
  - play 5 at scenes.py:232, 30 frames: all frames differs (max 0.209), first differs (max 0.209), stripped differs (max 0.209); leaves: FadeIn, library, rate smooth, args scale=0.5 [shape], overlap none, carriers none; FadeIn, library, rate smooth, args none, overlap none, carriers Text stepped live off scene in mobject writes translation
  - play 7 at scenes.py:234, 30 frames: all frames differs (max 0.145), first differs (max 0.145), stripped differs (max 0.145); leaves: FadeIn, library, rate smooth, args scale=0.5 [shape], overlap none, carriers none; FadeIn, library, rate smooth, args none, overlap none, carriers Text stepped live off scene in mobject writes translation
  - resume at play 5 frame 239 (in a play, library caller): Text stepped, its updaters move points, follows points, constant none, stays
  - resume at play 7 frame 305 (in a play, library caller): Text stepped, its updaters move points, follows points, constant none, stays
