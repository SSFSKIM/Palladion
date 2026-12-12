# C3 V7: the clip returns its cut's bounds, removing K5.d's pass over a cut plot's points

> **Status: in force on `C3`'s ruling** (2026-12-12), replacing this file's clamp proposal. The clamp was rejected by its architectural read: making it sound needed a bisection for R's edges, an intersection with float32's range, a tie claim weakened to a bound on each row, and form flips in both directions against today, which left only an O(1) switch to show for moved bytes and a new proof. The clip accumulating its cut's bounds as it writes keeps every byte and every decision of today, and its cost measures as nothing. `cpp/eval/` is `C3`'s from `C1`'s close; `V7` builds this in `curve_clip.*` and `K5.d`'s writer (`frame_snapshot.cpp`, `scene_impl.h`), on branch `c3/v7-fused-bounds`. `C12`'s `N1` builds its writer against `drawn_path` as stated in section 1, and nothing on it before this file's commit is on trunk.

## Goal

K5.d's switch reads a clipped plot's bounds (`RebaseInput::bounds`). Until now the writer took them by a second pass over the cut (`bounds_of` in `Realizer::rebased_draws`), about 27 instructions a point. The clip already visits every point it writes, so it takes the bounds there, and both writers get the same bounds by construction.

## 1. The contract (`curve_clip.h`, `scene_impl.h`)

```cpp
std::shared_ptr<const EvaluatedPath> clip_curve(const std::shared_ptr<const EvaluatedPath>& path,
                                                const Bounds& local_bounds, const Mat4& world,
                                                const std::array<double, 2>& half,
                                                std::size_t* grown_box_drops = nullptr,
                                                Bounds* cut_bounds = nullptr);
std::shared_ptr<const EvaluatedPath> drawn_path(const SceneEvaluator::Impl& e, const EvaluatedNode& n,
                                                std::uint32_t i, Bounds* bounds = nullptr);
```

Where `cut_bounds` is given, the clip writes into it the bounds K5.d's switch reads for what it returns:
1. **Doubles, as accumulated.** Nothing is rounded outward or narrowed to float32: the decision takes doubles, and narrowing comes after it.
2. **Bit-equal to today's in every case.**
   - The clip returns its input (null, incomplete, empty bounds, wholly inside, or not an open polyline): `local_bounds`, as given. Today's writer passes `n.local_bounds` there, not the points' bounds.
   - Otherwise: what `bounds_of(cut)` gave. Each point is folded in as `put` writes it, by `std::min(lo, x)` and `std::max(hi, x)` per axis, which are the pass's comparisons in the pass's argument order, so of `-0` and `+0` the first written is kept by both bounds, as the pass keeps it. Every point the clip writes passes `f32()`, so is finite, and the pass's skip of non-finite points never applies. The z coordinate is 0, as the pass writes it.
   - An empty cut: `Bounds{}`, what the pass returns for no points. `overlay_magnitude` of it is NaN, `decide_rebase` answers Plain, and since `geometry()` returns nothing for empty verbs, `draws()` writes **no draw record**, as today.
3. **One test says so.** The clip's sweep (`TheSweepHoldsEveryProperty`, over 4.2 million segments at each of five frame sizes) asserts the returned bounds `memcmp`-equal to the pass over the returned cut (the source's bounds where the source is returned). `TheBoundsItReturnsAreAPassOverWhatItReturns` covers `-0` then `+0` and the reverse (asserting the sign each bound keeps), the source returned whole with bounds unlike its points', the empty cut, and a run that leaves and comes back.
4. **Through `drawn_path`.** `drawn_path` passes the clip's bounds out (the node's `local_bounds` for a path it draws as it is), and the frame's cut memo (`drawn_once`) keeps them beside the cut. `rebased_draws` takes them from there; its pass is gone. `N1` calls `drawn_path`, not `clip_curve`, and keeps the cut and its bounds together in its memo, once per distinct cut.

The clip stays pure and callable from any thread: it keeps nothing.

**No byte moves.** The cut is written exactly as before, and the bounds the switch reads are bit-equal to the pass's, so every decision, record and frame key is today's.

`RebaseInput::bounds`, as rewritten:

> The bounds of the geometry the plain form writes: for a clipped plot, its cut's, as the clip takes them while it writes the cut (clip_curve's `cut_bounds`: the node's local bounds when the cut is the path itself); otherwise the node's local bounds. A cut plot's local bounds in their place would flip the form at exactly kRebaseM0. They are the cut's as written: no rectangle derived from the node's bounds and the clip's box stands in for them, since the points the clip places can pass both, by its placement error (curve_clip.h).

## 2. The branch

Three commits on 740dcf909:
- the fused bounds (`clip_curve`'s `cut_bounds`, `drawn_path`'s `bounds`, the memo, the pass removed, the tests);
- `put` kept inline (`__attribute__((always_inline))`): the compiler already outlines it on trunk, a call a point, and the accumulation made it larger still;
- the box's finiteness folded into the outcodes' test (`!(code0 | code | box_bit)`), one branch a segment fewer.

## 3. The count

callgrind on palladion-cpu, per frame = (frames 0:11 − frames 0:1) / 10, 1 step, the schema-27 cost packages. "main + inline" is trunk with only the inline attribute, the control that separates the accumulation from the inlining.

| | trunk | trunk + inline | fused, plain | fused + inline | + box_bit (the head) |
|---|---|---|---|---|---|
| plotscut_still, frame | 80,622,230 | 78,692,360 | 80,015,427 | 76,886,982 | 76,787,034 |
| `clip_curve`, inclusive | 14,554,903 | 12,624,923 | 15,535,767 | 12,407,527 | |
| `rebased_draws`, self | 1,595,210 | 1,595,210 | 3,000 | 3,000 | |
| plotscut_pan, frame | 73,863,424 | 72,249,641 | 73,332,318 | 70,787,724 | 70,687,759 |
| plotsxcut_still, frame | 73,260,571 | 71,285,311 | 72,635,761 | 69,423,990 | 69,324,033 |
| cost_still (no cut), frame | 322,044,600 | 322,044,596 | 322,074,598 | 322,074,588 | 322,074,599 |

- The accumulation against its control: `clip_curve` 12.41M fused against 12.62M without, within code generation's noise, while the 1.6M pass goes. The plain fused form's 0.98M was the outlined `put` growing, and it does not ship.
- The head against trunk: plotscut_still −4.8%, plotscut_pan −4.3%, plotsxcut_still −5.4%. Of that, 1.6–2.0M a frame is the inlining alone (a cost trunk pays independently), 1.3–1.6M the pass, 0.1M `box_bit`.
- The path with no cut pays about 6 instructions for each of cost_still's 5,000 curves drawn whole (+0.009%), the bounds passed through `drawn_path` and the memo. It stays.

## 4. The keys

`keys_compare2.py`, every frame at 1 and 8 steps, against trunk's binary (740dcf909):
- the population: the five supported examples (built through their scripts at schema 27), the four cut-plot packages (plotscut and plotsxcut, still and panned), and the four cost packages without a cut (still, pan, plots still, plots pan);
- the head (11b9d7395): forward over all of them, 16,138 frame keys, **0 differ**; reverse over the cut-plot packages and the examples, 11,338, **0 differ**;
- fused + inline (5718b4a2d): the same populations, 16,138 and 11,338, **0 differ**;
- the plain fused form (e12748407): forward over the eight cost packages, 9,600, and reverse over the cut-plot packages, 4,800, **0 differ**.

## 5. The three fixtures

In the kit, `cpp/eval/tests/k5d_clip_fixtures.h`, for any writer that decides the switch from the clip's bounds; `N1`'s corpus includes it from there (its D9 corpus is built from `cpp/eval/tests/`'s kit). Each is one traced curve under the marked view group, the default frame (8 units high), so the clip's box's y edge is 1024 frame units, `kRebaseM0` exactly; no libm function. `curve_clip_test.cpp` runs each frame by frame: the bounds `drawn_path` returns are `memcmp`-equal to a pass over the cut (the local bounds where the plot is drawn whole), the snapshot succeeds, and the form is recorded.
- **The y-edge tie** (`k5d_y_edge_tie`): a still, centred view; x = t/2, y = 3000 t over [-1, 1], cut at both y edges. Magnitude exactly `0x1p+10` at every frame: **plain** at every frame.
- **The panned crossing** (`k5d_panned_crossing`): x = t/2, y = 500 t, the view panned up from 0 to 1000 units over 20 frames. Magnitude 500 + pan: whole and plain, then cut at the top edge; **plain through frame 10, re-based from frame 11**, once.
- **The turned world** (`k5d_turned_world`): the tie's plot under an axes group turned by the quaternion (0, 0, 0.6, 0.8) (not a quarter turn) under the still view; a view group may not itself carry a Rotation. **Cut and re-based at every frame.**

The tests pass with Apple clang on the MacBook and, at cc6c56fb4, in release and under sanitize on palladion-cpu (`ctest -R 'pld_eval|pld_curve'`, 13 of 13), where K5dCriteria parts a and b also pass (290 bound runs with 14,500 snapshots compared in reverse and fresh, 0 differing, and 0 draws past the switch in the five supported examples; 116 runs over decades 10 to 13 with 5,800 snapshots, 0 differing and 0 instants refused). Part c, the 3.5-hour crossing run, was not run: no byte of any package moves. The bit equality on them is the claim that a writer taking these bounds decides as trunk does.

## 6. Hashes

The branch, to be pushed as `c3/v7-fused-bounds`: 07fa8eecb (the fused bounds), 599a92610 (`put` inline), 64a40af37 (`box_bit`), a8bda1e9a (the fixtures). The counts and keys above were taken on the same code under its local hashes before the messages were reworded: e12748407, 5718b4a2d and 11b9d7395.
