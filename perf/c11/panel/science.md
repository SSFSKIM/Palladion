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
