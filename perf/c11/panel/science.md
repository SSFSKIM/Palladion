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
