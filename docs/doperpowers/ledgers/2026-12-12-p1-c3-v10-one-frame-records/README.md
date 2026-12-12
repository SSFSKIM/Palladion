# One-frame records (C3 V10, for V3's solve page)

What the pinned Manim CE 0.20.1 does on the frame where one animation's alpha reaches 1 and, in the same frame,
another animation begins or is set up. Every statement below comes from `records.jsonl`. The unit is the bucket
(`set-up`, `begin`), not the 196 rows: `rows-to-buckets.tsv` maps each row to its bucket.

## Files

- `records.jsonl`: one JSON line per scene, 49 lines, keyed by `key` (below). Each line holds `manim` (0.20.1 on every
  line), `fps` (30), `shared` (the shared frame `k`, how it was found, and the frames of the two events that meet there),
  `plays` (each play's first frame, its frame count and its top-level animations), `events` and `frames`. The file's
  docstring in `oneframe.py` defines each field.
  - `events` covers the whole scene, every play. It lists every `_setup_scene`, `begin`, `interpolate` (with
    `alpha`), `finish` and `clean_up_from_scene` call of every animation, top level and nested, and every `Scene.add`,
    `remove`, `replace` and foreground-list call. Each event has the `frame` it falls before and the `parent` event
    whose call made it. Updater calls are logged too; no scene here has an updater, so there are none.
  - `frames` holds frames k - 1, k and k + 1, each read as the frame is drawn: `Scene.mobjects` and
    `foreground_mobjects` (top level, with each one's family) by label, and the 15 writers-golden columns of every
    object the scene or its animations name.
- `oneframe.py`: the recorder and the 42 minimal scenes. It runs one scene per process and appends one line.
- `run.sh`: runs every key in turn, niced, on palladion-cpu.
- `corpus_cases.json`: the 7 corpus cases, copied unchanged from main's (`bdc60aff1`)
  `python/palladion/timeline/tests/scenelist_gen/scenelist.json` and `owners_manim.json`. They are replayed through
  that directory's `generate.py` (`play_case`).
- `rows-to-buckets.tsv`: V3's row table (196 rows and a header). Its columns are test id, kind, bucket/variant
  (`begin/…` means both forms) and the events as the census truncated them.

## How it was made

The scenes ran on palladion-cpu, in C3 V10's pinned Manim CE 0.20.1 environment (read-only, with its TinyTeX on
`PATH`), one scene at a time under `nice -n 19`. The working directory held `oneframe.py`, `run.sh`,
`corpus_cases.json` and `scenelist_gen/generate.py` (main's, via `git show origin/main:<path>`):

    sh run.sh            # each key: env -i HOME PATH PYTHONHASHSEED=0 OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1 \
                         #   nice -n 19 <venv>/bin/python -P -s -B oneframe.py KEY records.jsonl

`PYTHONHASHSEED=0` is `generate.py`'s rule. `TransformMatchingShapes` matches through `hash()` keys, and the seed
fixes them. The flag `-I` would ignore the seed, so `env -i -P -s` isolates the run instead.

Each scene goes through a real `Scene` at 30 fps in a dry run. The raster is stubbed as in the writers golden
(`tests/parity/generators/writers.py`): `render` records the frame, and `update_frame` and `save_static_frame_data`
do nothing. A static `Wait` play records each frozen frame.

The recorder wraps `_setup_scene`, `begin`, `interpolate`, `finish` and `clean_up_from_scene` on every `Animation`
subclass that defines them. A call is logged once per animation and method on the call stack, so a `super()` chain
through an override is one event, and each group member is its own event. The 7 corpus replays give back the
per-play `after` lists that main records (`after_matches_record` is true on all 7). Two full runs gave
byte-identical files.

Frames count across the scene's plays from 0. An event "at frame k" happens after frame k - 1 is drawn and before
frame k is drawn. So a play's closing `finish` and `clean_up_from_scene` carry the next play's first frame. Each
frame record also gives `play_frame`, the frame's index within its play.

## Keys and scenes

All shapes are Manim's defaults with `fill_opacity` 0.5. Each animation has the default 1 s run time and rate.

- **`set-up/<C>-<same|other>`** (10). One play, `G = AnimationGroup(S = Succession(A = FadeIn(a), B = FadeIn(b)), C)`.
  `a` is a Square at (-3, 0), `b` a Circle at the origin and `c` a Triangle at (3, 0). C acts on `b` (same) or on
  `c` (other), and its run ends at 1 s, the frame where S sets B up.
  - `fadein` is `FadeIn`, `fadeout` is `FadeOut`, `laggedstart` is `LaggedStart(FadeIn(m))` and `group` is
    `AnimationGroup(FadeIn(m))`.
  - `indicate-other` is `Indicate(c)`, and `replacement-other` is `ReplacementTransform(c, t)`, with `t` a Star at
    (0, 2).
  - What C acts on starts on the scene for `fadeout`, `indicate` and `replacement`.
- **`begin-group/<X>-<same|other>`** and **`begin-plays/<X>-<same|other>`** (16 each). `Y = FadeIn(y)`, with `y` a
  Square at (-2, 0). X acts on `y` (same) or on `z`, a Triangle at (2, 0) (other); `z` starts on the scene unless
  X is a `FadeIn`.
  - `begin-group` is one play, `G = AnimationGroup(Y, X, lag_ratio=1)`, so X's offset is Y's end.
  - `begin-plays` is `play(Y)`, then `play(X)`.
  - X is one of `fadein`, `fadeout`, `indicate`, `replacement` (`ReplacementTransform`), `fromcopy`
    (`TransformFromCopy`) or `fadetransform` (`FadeTransform`), each to `t`, a Circle at (0, 2). In the Transform
    family, X's source is the object it acts on: `y` for same, `z` for other.
  - `transform` is `TransformMatchingShapes(m, t)`, with `t = VGroup(t.sq Square at (-1, 2), t.tri Triangle at
    (1, 2))`. Its pieces keep the names Manim gives them, as `Name@n`.
  - `group-same` is a `Succession`: `Succession(X.0 = Indicate(y), X.1 = FadeOut(y))`.
  - `group-other` is an `AnimationGroup` holding a `LaggedStart`: `AnimationGroup(X.0 = LaggedStart(X.0.0 =
    FadeIn(z), X.0.1 = FadeIn(w)))`, with `w` a Star at (0, -2).
- **`corpus/<case>`** (7). Each case is replayed through `generate.py`'s `play_case`, using `generate.py`'s names.
  Its set-up and other animations are V3's: gen0362 (a6, a8), gen0398 (a5, a7), gen0562 (a9, a12), own0549 (a2,
  a5), own0601 (a2, a5), own0607 (a4, a8) and own0789 (a3, a5).

Labels follow two conventions:

- A group animation's `Group` takes the animation's label. A `FadeTransform`'s group and its copy of the target take
  the label and the label + `'`.
- Anything else Manim makes is labelled `Name@n`, its Manim name and its order of first sight in that line.

**Show and Add have no Manim scene.** `begin/show-?` is an SDK test class (`Show`) with no Manim counterpart. Add
(`begin/add-?`) is a `scene.add` between plays, not an animation that can begin on a frame.

## What the records show

In every scene the shared frame k is frame 30 of its play, at t = 1.0 exactly, where the ending animation's alpha
is exactly 1.0.

- In `set-up` and the corpus, the set-up lands on the frame where the other animation's alpha first reaches 1
  (`shared.agree` is true on all 17).
- In `begin-plays`, Y's alpha reaches 1 (its finish) and X begins on the same frame.
- In `begin-group`, X begins at frame 0, not at k. On k, X is first interpolated, at 0.

Below, "invisible" means fill alpha and stroke alpha both 0.

### set-up (10 scenes)

**Calls on frame k.** Everything on frame k happens inside the one `G.interpolate(0.5)`, in list order:

1. S's interpolate calls `A.finish` (A's interpolate at 1.0).
2. `B._setup_scene` runs. It calls `scene.add(b)` only when `b` is not already in the scene's family, so it adds
   `b` in the 6 `other` variants and nothing in the 4 `same` ones.
3. `B.begin` runs, with its own `interpolate(0)`, then S's `B.interpolate(0)`.
4. Last, `C.interpolate(1.0)` runs (for LaggedStart or AnimationGroup C, also its member's).

C has no finish or clean-up on frame k: those come at the play's end (frame 60). On frame k + 1, C is interpolated
at 1.0 again, after B's 0.033. From k + 2, C is not interpolated.

**What is drawn on frame k.**

- **other.** `b` is newly in the family, at B's alpha 0, so it is invisible. `c` is at C's end state:
  - shown at 0.5/1.0 for fadein, laggedstart and group;
  - invisible but still in G's family for fadeout;
  - back at its own size for indicate;
  - at `t`'s place for replacement.

  `a` is at A's end state.
- **same.** C's alpha-1 write lands after B's alpha-0 write, so `b` is drawn at C's end state on k and on k + 1:
  - 0.5/1.0 for fadein, laggedstart and group;
  - invisible for fadeout, where `b` sits in G's family.

### begin-group (16 scenes)

**Calls.** Manim sets up and begins every member at the play's start:

- `X._setup_scene` and `X.begin` (with X's interpolate at 0) are at frame 0, and X takes its starting copy there.
- X is not interpolated on frames 1 to 29.
- On frame k, inside `G.interpolate`, `Y.interpolate(1.0)` runs, then `X.interpolate(0.0)`. No begin happens there.
- X first moves on k + 1 (alpha 0.033), and Y is interpolated at 1.0 again on k + 1.

**What is drawn on frame k.**

- **other.** `y` is at Y's end state (0.5/1.0). X's object is at X's alpha 0, the state it has held since frame 0:
  - fadein: `z` was added at frame 0 and is invisible through k;
  - fadeout, indicate, replacement, fadetransform and transform: `z` is at its own full state;
  - fromcopy: the copy `t` has been drawn at `z`'s place since frame 0;
  - transform: the matcher's group is in G's family, and its fade-in target group was added at frame 0, invisible;
  - group: `z` and `w` have been invisible since frame 0.
- **same.** X's alpha-0 write lands after Y's alpha-1 write. X's starting copy dates from frame 0, when `y` was at
  Y's alpha 0. So `y` goes from 0.499 fill alpha on k - 1 to invisible on k, for fadein, fadeout, indicate,
  replacement, fadetransform, transform and group.
  - fromcopy is the exception: `y` stays at Y's end state, and the copy `t` sits at `y`'s place, invisible from
    frame 0 through k.

### begin-plays (16 scenes)

**Calls.** After play 1's last drawn frame (29, Y at 0.967), these run in order, all at frame k:

1. `Y.finish` (Y's interpolate at 1.0), then `Y.clean_up_from_scene`.
2. `scene.play` for X. It adds X's non-introducer object or group first (fromcopy's `t`, fadetransform's and
   transform's group, group's group).
3. `X._setup_scene`, which adds an introducer's object when it is not already in the family (fadein-other's `z`,
   group-other's `w`).
4. `X.begin`, with its interpolate at 0, then the play loop's `X.interpolate(0.0)` at t = 0.
5. Frame k is drawn.

X first moves on k + 1.

**What is drawn on frame k.**

- **other.** `y` is at Y's end state (0.5/1.0) in all 8. X's object is at X's alpha 0:
  - fadein: `z` is added at k, invisible;
  - group: `z` invisible and `w` added at k, invisible;
  - the others: `z` at its own full state.
- **same.** X's starting state is taken from `y` after Y's finish:
  - fadeout, indicate, replacement, fadetransform, transform and group: `y` is drawn at Y's end state;
  - fromcopy: the copy `t` is added at k at `y`'s place, at full;
  - fadein: `y` is drawn invisible on k (FadeIn's alpha 0) after 0.499 on k - 1.

### corpus (7 cases)

The run agrees with V3's table on every case. The shared frame is frame 30 of the step's play: global frame 60, 90,
120, 30, 30, 60 and 60 for gen0362, gen0398, gen0562, own0549, own0601, own0607 and own0789. Each case's set-up
lands inside its parent Succession's interpolate, between the previous member's `finish` and the other animation's
`interpolate(1.0)`. The other animation is always later in the call order.

- **gen0362** (play 2). The order on frame k:
  1. a3 (`FadeIn(x1)`) is interpolated at 1.0.
  2. a5 (`FadeOut(x2)`) finishes.
  3. a6 (`FadeIn(g1)`) is set up, and its set-up calls `scene.add(g1)`. It begins, with its interpolate at 0.
  4. a8 (`FadeIn(x0)`) is interpolated at 1.0.

  The add restructures `Scene.mobjects` from `[x1, x0, x1, x0, x1, x0, a2, a7]` to `[g1]`, and the groups a2 and
  a7 leave the family. g1's family is invisible at k. Within it, x1 (which a3 had at 0.997 on k - 1) is overwritten
  to 0 by a6's begin, and x0, a member of g1, has stroke alpha 1.0 because a8 writes after a6.
- **gen0398** (play 2). a4 (`FadeIn(x0)`) finishes, then a5 (`FadeIn(x1)`) is set up without an add, because x1 is
  already in g1's family. a5 begins at 0, then a7 (`FadeIn(x1)`) is interpolated at 1.0. Both act on x1, which is
  drawn at a7's end (1.0). The lists don't change.
- **gen0562** (play 4).
  - a5 (`FadeOut(x1)`) and a6 (`FadeTransformPieces`) are interpolated at 1.0.
  - a8 (`Wait`) finishes, then a9 (`ReplacementTransform(x3, t3)`) is set up without an add and begins at 0.
  - Last, a12 (`LaggedStart`) and a11 (`Wait`) are interpolated at 1.0.

  The lists and the drawn state of the named objects match k - 1, apart from the fades completing.
- **own0549** (play 1). a1 (`FadeIn(x1)`) finishes. Then a2 (`TransformMatchingShapes(x1, t1)`) sets up its three
  members, which adds `a2.fade_target` as a new top-level object, invisible. The members begin at 0, then a5/a4
  (`ReplacementTransform(g1, t2)`) is interpolated at 1.0.
- **own0601** (play 1). The same shape: a1 (`ReplacementTransform(x3, t1)`) finishes, a2
  (`TransformMatchingShapes(x2, x1)`) is set up, adding `a2.fade_target`, invisible, and begins. Then a5/a4
  (`TransformFromCopy(g0, t2)`) is interpolated at 1.0.
- **own0607** (play 2).
  1. a3 (`TransformMatchingShapes`) finishes, with its three members.
  2. a4 (`AnimationGroup`) and its members a5 (`TransformFromCopy(g1, t3)`) and a6 (`FadeTransform(x2, t7)`) are
     set up without adds, then begin at 0.
  3. a8 (`FadeIn(g2)`) is interpolated at 1.0.

  t3's family and a6's copy of the target, `a6'`, have been in the drawn family since the play's start. Before k,
  `a6'` was drawn at t7's place with stroke alpha 1. On k they jump to their start states: t3 to g1's place, and
  `a6'` to x2's place, invisible.
- **own0789** (play 2). a2 (`Indicate(x0)`) finishes, then a3 (`ReplacementTransform(x1, t1)`) is set up without
  an add and begins at 0. Then a5 (`FadeOut(g0)`) is interpolated at 1.0. x0 is in g0, so it is invisible at k.
  x1 is drawn at its own state.
