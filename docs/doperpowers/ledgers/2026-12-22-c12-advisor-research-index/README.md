# The performance and quality team's research, 12-15 to 12-22: an index

**Look here before you design or try something in rendering, motion blur, lighting, delivery or edit reuse.** The advisor session and its leads studied 131 topics in 278 notes that are not on `main`. Each row says what was asked, what came out, how strong the evidence is, and where the result went.

| Theme | Rows | keep / open / mixed / reference / drop |
|---|---:|---|
| [Lighting: shadows, reflections, image-based light, relighting](lighting.md) | 24 | 0 / 2 / 13 / 4 / 5 |
| [Motion blur and moving edges](shutter-and-edges.md) | 42 | 14 / 6 / 13 / 5 / 4 |
| [3D geometry, transparency lists, picking](3d-geometry-and-transparency.md) | 32 | 10 / 6 / 10 / 1 / 5 |
| [2D ink, and 2D cards inside 3D](2d-and-overlays.md) | 15 | 7 / 3 / 3 / 2 / 0 |
| [What an edit can keep](reuse-after-edit.md) | 48 | 16 / 8 / 16 / 2 / 6 |
| [Files, encoders, lossless delivery](delivery-and-encoding.md) | 26 | 8 / 10 / 6 / 2 / 0 |
| [Frame memory and scheduling](frame-loop-and-memory.md) | 10 | 1 / 1 / 4 / 3 / 1 |

**This is a finding aid and not evidence.** Agents wrote the rows from the notes on 2026-12-22. Before a design rests on one, open the note: most state narrow conditions that a row cannot carry.

## Reading a row

- **Verdict** is the note's own last word: *keep* recommends it, *open* was not decided, *mixed* pays only in the case stated, *reference* is a measurement or a bound with no proposal, *drop* rejects it. It is not a decision of the project.
- **Evidence** is the strongest kind behind the finding. Of 197 rows, 145 rest on a CPU model and 30 on reasoning; 8 were timed on a GPU. A CPU count of work saved is not a speedup.
- **Taken** names a pull request or a document only where a search found the link. "Not traced" means none was found, not that nobody used it. States are as of 2026-12-22, 18:00 KST.
- **Note** is `<commit>:<path>`. Read it with `git show <commit>:docs/doperpowers/ledgers/<path>`.

**Where the notes are.** On GitHub since 2026-12-23, outside the branch list, so an ordinary fetch does not bring them: `refs/archive/2026-12-23/<branch>` holds 700 local branches of every lane, 3,683 commits that had never been pushed. Fetch them once with `git fetch origin 'refs/archive/2026-12-23/*:refs/archive/2026-12-23/*'`, or open one in a browser at `https://github.com/SSFSKIM/Palladion/blob/<commit>/docs/doperpowers/ledgers/<path>`. They are kept as they were written: nothing there is reviewed or current. Source files and raw `.counts` tables sit beside the notes in the same commits.

## Findings that `main` does not reflect

Each is worth a decision by whoever next works there. None is adopted by being listed.

1. **Shutter steps sit at the start of their intervals, and centring them looks clearly better.** `SceneEvaluator::step_times` places step `s` of `N` at `s/N`. Four CPU studies on different scenes compared this with interval centres or the times `2j/15` at eight steps, and each found a large drop in error: for centres, 3.49 to 0.95 levels RMS on the classroom reveal, 2.75 to 0.85 codes on a full-frame parallax pair, 11.81 to 0.89 on an illustration panel. Picking must still use the frame's opening, which costs a separate evaluation. No GPU cost or whole shot was measured. Rows: [motion blur](shutter-and-edges.md). Relevant once a preset turns motion blur on; all built-in presets use one step today.
2. **The usual prefiltered environment lookup fails at grazing angles.** Root `I4` and `C5` plan image-based lighting. On synthetic maps at roughness .35, the best possible lookup by reflection direction still misses by 35 to 48 codes near the horizon, and by nothing facing the viewer. Rows: [lighting](lighting.md). The [3D light design](../../specs/2026-12-23-c5-3d-light-design.md) links it since 2026-12-23, and finding 3.
3. **A large-blur gather pass cannot focus sharp reflections** from colour and depth alone (a toy scene at roughness .06). `C5` plans one for large circles of confusion. Rows: [lighting](lighting.md).
4. **Relighting from stored hits.** The below-package design (4.13) keeps it as an option; a note of 2026-12-22 argues, by reasoning only, against a GPU trial. Rows: [edit reuse](reuse-after-edit.md), [lighting](lighting.md).
5. **The softer rule for grouping shutter steps needs less memory than root `I4` records.** `I4` gives up to 24 slots of 120 B a pixel; a later note reaches identical output with four slots (480 B) and a few rereads. `I4` cites `2026-12-20-classroom-joint/PARALLAX-EDITS.md`, which is one of these unpublished notes. Rows: [motion blur](shutter-and-edges.md).
6. **A still overlay over moving 3D does not mean still pixels**, and packed overlay pixels cannot be blended by exact edge area later. The second matters before `N5` fixes its output format. Rows: [motion blur](shutter-and-edges.md).
7. **Joining strips from several NVENC sessions** needs constrained mode set for each picture as well as for the session; with plain settings the joined picture is wrong. The decoder ledger records only that joined strips decode. Rows: [delivery](delivery-and-encoding.md).
8. **A revised lossless file can be built from the old file and the changed slices**, byte for byte, with an encoder profile the shipped sink does not use. A candidate for `C7`. Rows: [delivery](delivery-and-encoding.md).

## Left without an owner when the leads changed work

Checked on 2026-12-23 against the designs and plans on `main`, the open pull requests and the leads' records. Nobody was found to be working on these. A row goes when somebody takes it or decides against it.

| What | Where it stands | What would move it |
|---|---|---|
| Small marks on **lit** 3D cards can still vanish, and coverage is wrong where marks on a card overlap inside a pixel | #635 fixes small marks on unlit cards, awaits its Mac jobs, and says it leaves both of these. The C12 design (`N4`, "Two quality rows owed after parity") owes a second row, "the loss of correlation along a card's joints" | An owner after #635 lands |
| Centred shutter times (finding 1 above) | Not raised since 2026-12-21. It concerns the plain-steps form alone: `--shutter-steps`, and scenes the two-view form does not draw yet | A decision by whoever next changes `SceneEvaluator::step_times` |
| What no shutter step changes in a formula surface, computed once a frame | A candidate in the C12 design (`N4`), not built. Two views instead of eight steps leave at most half of that work to save | A scene whose formula surfaces take a large share of a blurred frame |
| Indexed drawing on a smooth mesh | The design says no time has been measured. One has: `classroom`, one step, L4 at 1500 MHz, 2026-12-22: 585 against 584 frames a second at 1080p and 142 at 4K in both, so the switch was dropped for that view. The smooth `W-3d` surface, where the count promises most (23.8 to about 8 million vertex runs), was not timed | A film limited by its vertex stage |
| The straightforward port, the middle arm of the three-arm comparison | Still a condition for closing `N4` in the C12 design. Today's renderer and the finished loop have been compared on the L4; no run of the middle arm is planned | Run it, or strike it from the condition |

## Whole-shot rates measured on `palladion-l4`, 2026-12-22

These were in no document. The medians below were recomputed from the raw records, which are not in the repository. Rendering only: frames reach memory, and nothing is encoded or copied out.

**2D, whole videos, frames a second** (core at `e7476cf81`, four runs each, natural clocks; "reuse" is today's renderer skipping frames that repeat):

| Video | 1080p today / reuse / new loop | 4K today / reuse / new loop |
|---|---|---|
| `linearity` | 614 / 815 / 1,134 | 266 / 306 / 230 |
| `projectile` | 367 / 422 / 910 | 229 / 250 / 228 |
| `recap` | 314 / 453 / 873 | 202 / 253 / 232 |
| `illustration` | 38 / 45 / 132 | 26 / 32 / 73 |

The new loop leads everywhere at 1080p. **At 4K it is slower than today's reuse mode on all three mathematics videos**, by 8 to 25%. This loop still redraws held frames and builds 2D with the present CPU builder. Window 26; window 32 gives 246 on `recap` at 4K and is within 4% elsewhere.

**3D, `classroom`, steady frames a second** (core at `f0ad97d7e`, eight runs each; the first third and last sixth of the frames left out):

| | Today | New loop | New loop, no lists for opaque frames |
|---|---:|---:|---:|
| 1080p, one step, natural clocks | 693 | 608 | 683 |
| 4K, one step, natural clocks | 167 | 144 | 160 |
| 1080p, eight steps, held at 1200 MHz | 80.2 | 70.9 | 79.3 |
| 4K, eight steps, held at 1200 MHz | 19.3 | 18.1 | 19.4 |
