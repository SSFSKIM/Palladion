# Unfiltered science development draw

One whole chapter **selection** per physics or chemistry series in
the [development masters](masters.md), then one shot within that
chapter, with the same scene eligibility as [math](README.md).
Draw by name, before inspecting contents, independently of the
chapter-motion coverage panel. No tag, shot length, previous port,
SDK or judgment filter. Preserve a missing or unsupported pick as a
gap. Use the base scene movie and script even when the selected final
master is a repair: these are not guaranteed to be the same cut.
No anchors or reserved series. One draw per series gives no useful
precision estimate. Compare each port to its own movie, not to the
master. Use complete opening, closing and spoken holds, and choose
one meaningful revision per port.

```sh
tools/env python3 -I -B - "$REF" <<'PY'
from hashlib import sha256
from pathlib import Path
import sys
sys.path.insert(0, ".")
from perf.c11.panel import masters, sample
root = Path(sys.argv[1])
def rank(name):
    return sha256(("c11-science-v1/"+name).encode()).digest()
for series in ("ap1", "ap2", "apchem"):
    p = min((r["project"] for r in masters.load() if r["project"].startswith(series+"-")), key=rank)
    source = root/p/"source"
    names = sorted(s.scene for s in sample.scenes(p, (source/"scenes.py").read_bytes())
                   if (source/sample.MOVIES/(s.scene+".mp4")).is_file())
    shot = min(names, key=lambda n: rank(p+"/"+n), default=None)
    print(p, len(names), sha256("\n".join(names).encode()).hexdigest(), shot)
PY
```

## A missing stratum

At `320a3a4e2` the original rule above returned:

| Chapter | Eligible | Pick |
|---|---:|---|
| ap1-u4c01-momentum-impulse | 11 | S05_Theorem |
| ap2-u14c05-thin-film | 0 | **Gap** |
| apchem-u7c05-le-chatelier-q-vs-k | 12 | S06_Squeeze |

The thin-film release kept its finished scene movies outside the
usual directory. The conventional path even contains partial batches
in two other chapters. This is a sampling problem, not a reason to
redraw a more convenient lesson.

**Follow-up before ranking the recovered clips.** Retain the original
gap. On the same 155 projects as the master audit, locate exactly one
base directory with a movie for each numbered scene class and no
extras. Include letter suffixes; don't count supporting classes that
merely have a build method. Reject ambiguous directories, don't combine
partial ones or use repairs. Check the actual dimensions, nominal rate
and frame count of every clip. Apply exactly the original two-stage
hash order to this extended roster. Compare the composition and
completed chapter motion of the included and missing groups. This
extends the sampling frame; it does not retroactively expand the
[original math sample](motion.md).

## Observed coverage

The [recovered roster](scene-roster.jsonl.gz) has 1,932 distinct
MP4 hashes and 2,940,621 nominal 1080p30 positions. FFprobe checked the
headers, not a full decode. Each entry binds the script and clips,
not the assertion that every clip came from that exact script.

| Series | Chapters | Absent from old path | Clips at old path | Clips in complete sets |
|---|---:|---:|---:|---:|
| Physics 1 | 18 | 0 | 220 | 233 |
| Physics 2 | 26 | 8 | 244 | 344 |
| Chemistry | 45 | 12 | 401 | 551 |
| Calculus AB | 45 | 1 | 522 | 534 |
| Linear algebra | 21 | 14 | 86 | 270 |
| Total | 155 | 35 | 1,473 | 1,932 |

Within these 155 projects, the old path has **no clips for two
thirds of linear algebra chapters**. It also has incomplete sets
for energy conservation (2/15) and transformations (6/12); all eight
differ in bytes from their namesakes in the complete directories.
They need not differ visually. No mixing the two versions.

The extended roster at `80e5012a3`'s directory rule gives the same
Physics 1 and Chemistry picks and **S05_WhichReflectionFlips** among
13 base clips of the original Physics 2 chapter. The same seed and
chapter; the new movie directory is `final_scenes`. These are not
three new chapter draws in addition to the first two.

Six chapters have a different summed base length than their judged
master. Even matching counts wouldn't prove cut or picture identity.
Reproduce the selection offline or rebuild from the local set;
compare the **uncompressed** hash to `scene_roster.ARCHIVE`:

```sh
tools/env python3 -B -m perf.c11.panel.scene_roster
tools/env python3 -B -m perf.c11.panel.scene_roster --collect "$REF" > "$NEW_JSONL"
```

## What the three adaptations reproduce

**5,862 positions in each version.** The highest ink overlap does
not correspond to the most motion. On the cart, none of 2,721
transitions reached the broad threshold. Chemistry alone contributes
178 of 215 broad reference pairs. Even with 97% pooled ink overlap
it loses 20 of them, and adds six. A score pooled over the shot can
hide a mistimed transition or a mismatch at a cut.

Original movie vs every 1920×1080 one-step CPU Hybrid64 luma frame,
same [method and thresholds](chain/README.md#all-positions-not-just-the-stills).
No masking, warping or removal of holds. Ink is Y′ ≥60. Report broad
transitions in both, the reference alone and the port alone. **Not**
a visual approval or a measure of chroma fidelity.

| Shot | Positions | Both | Reference only | Port only | Pooled ink IoU | Worst nonempty frame (IoU) |
|---|---:|---:|---:|---:|---:|---:|
| [Impulse](../library/impulse/motion.json) | 2,722 | 0 | 0 | 0 | 99.34% | 11 (0%) |
| [Thin film](../library/thin_film/motion.json) | 1,207 | 29 | 8 | 0 | 75.90% | 36 (68.20%) |
| [Squeeze](../library/squeeze/motion.json) | 1,933 | 158 | 20 | 6 | 97.46% | 1917 (38.25%) |

- [Impulse](../library/impulse/source.json) preserves the release's
  cart jumps. It also preserves a discrepancy that a smoother, more
  accurate simulation would hide: the two readouts finish at 3.00 and
  3.01. One integrates velocity a full step while the clock clamps.
- [Thin film](../library/thin_film/source.json) starts with a carried
  rule. The SDK's natural line was 30 px wider. Fitting eight phrases
  to the movie widths raised overlap from [55.56%](../library/thin_film/original-widths.json)
  to 75.90%, but broad matches fell from 33 to 29. The revised layout
  stays; report both results. These are fitted development comparisons.
- [Squeeze](../library/squeeze/source.json) bakes collisions, eight
  exchanges and a net association. Six simulation checkpoints limit
  cumulative numerical divergence. The plunger reads the previous
  volume during compression, 14.4 px behind the wall at 429. The
  molecule count changes at 1010 and the indicator one position later. These are source behaviors,
  not a model of a live simulation in the renderer.

[CPU builds and edits](science-inputs.json), Linux x86-64 at
`494e0b8c6`. Both versions have the same run counts within each shot.
Changing the force changes 965 positions, 402 new distinct keys.
Widening the inverted wave changes 317, 232 new. A longer reaction
halo changes 215, all new. These are exactly the frames with a ring
in either version, not spill from interpolating an adjacent table row. These are differences from each original;
none establishes a cache hit or time saving. The science scripts
produce silent visuals. Timed delivery and concurrent previews remain
unmeasured.

```sh
tools/env python3 -B perf/c11/suite.py --edits impulse thin_film squeeze
tools/env python3 -B -m perf.c11.panel.motion_pair "$BASE_SCENE_MP4" "$SHOT"
```
