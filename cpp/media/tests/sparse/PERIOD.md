# Can a fixed period help on the motion negative?

Physics is a deliberate test of a limit of the rolling proof, not a
source of a default lag. The sound field in
`39794df1d:perf/c11/library/physics/scene.py` emits a new crest every
0.8 seconds at 30 fps. Each crest gets a new entity number. Is it really
necessary to invalidate the entire display because of that number?
A 24-position lag preserves each six-position key phase. The sampled
clock, however, repeats a tick on play and wait boundaries. Even a
nominally perfect 24-frame loop has no right to a cache hit.

The authoring clock is used **only** to interpret the results, never
for admission. No change to any existing description, geometry or
frame key. The rolling study uses exactly the old view, scene, ordered
draw and geometry checks, including colors, stroke, material, transforms
and per-draw correspondence. Its first four parts are dense. The current
part must match the part four keys earlier at every omitted cell; all
current emitted cells must match the ordinary fresh renderer. The 24
previous full programs used for these checks are verification-only.
A transport would have to retain **four** sets of six packets instead of
one; the producer reserves five simultaneous 1 MiB books, not two. A
packet from the interior of a prior part is never a substitute for a key.

Use `pq-cold` built as in [COLD.md](COLD.md), with the same verified
original and key stream. Run with shell pipefail:

```sh
p=cpp/media/tests/sparse
build/release/bin/pq-cold "$video/physics.pldn" 24 | python3 -IB "$p/period.py" "$video"
```

With entities included, `fe35cdc8e` reached the expected negative:
all 185 parts dense, including all 123 completely aligned opportunities.
Apart from the four opening parts, five had no matched draws and 176
exceeded old-draw support limits. Including the seven holds, this means
8,934,300 new readback cells under immediate staging and 8,991,000
codec input cells. Not a single frame admitted. The screen reports this
as a failed improvement, not a broken image.

For the colour-only variant, `7bf0649e8`, use a separate consumer type
and a private hash domain ignoring the incidental entity number.
The ordinary consumer still includes it. Keep every bit of the actual
selected program comparisons; only on the omitted complement compare
copies of the two controls with the entity field cleared. This cannot
be used for picking. The six-frame lag control distinguishes the effect
of the identity from the effect of the period.

```sh
build/release/bin/pq-cold "$video/physics.pldn" colour6 | python3 -IB "$p/period.py" "$video" 6
build/release/bin/pq-cold "$video/physics.pldn" colour24 | python3 -IB "$p/period.py" "$video"
```

## Result

**The six-position motion negative is not a limit on cold reuse.**
On the frozen 1,110-position original all four arms matched the C11
ordered key stream. Neither entity removal alone nor the longer lag
alone admitted *any* histories. Together they admitted every fully
aligned candidate and no others. This is the authored period on a
chosen shot, not automatic discovery, not a guarantee on other motion.

| Lag | Compare | Initial full parts | Full refusals | Proved parts | Codec cells | Readback cells (staged) | Staged segments |
|---:|---|---:|---:|---:|---:|---:|---:|
| 6 | With entity | 1 | 184 | 0 | 8,991,000 | 8,934,300 | 26,583,797 |
| 6 | Colour only | 1 | 184 | 0 | 8,991,000 | 8,934,300 | 26,583,797 |
| 24 | With entity | 4 | 181 | 0 | 8,991,000 | 8,934,300 | 26,583,797 |
| 24 | Colour only | 4 | 58 | 123 | 3,436,560 | 3,396,060 | 19,554,988 |

Of 1,086 candidate positions, 754 advanced 24 simulation ticks, 304
advanced 23 and 28 advanced 22. All six phases aligned on 123 parts,
some on six and none on 52. Only the first group proved: eight parts
needed no raw input at all, the others 6–31 of 225 histories. Replaced
input in the 123 parts: 423,360 cells vs 5,977,800. The motion excerpt
612–629 had no aligned phases and stayed dense. The aligned comparison
300–317 took 25, 24, 25 histories. The 58 refusals include 54 over
the old support budget and four all-changed. All keep the full charge.

The positive arm checked 101,974 draw groups and gathered 6,613,496
snapshot bytes. The readback estimate includes 16,200 cells recovered
on holds where the last raw shape couldn't be used. See [COLD](COLD.md)
for accounting. No encoded files or timing on this arm. Next try to
recover the signal from the records rather than an authored constant.
