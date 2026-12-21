# A later cue can change earlier decoded frames

**Start checking before the edit.** Moving one word cue by 22 frames
changed the first source sample at position 71. In one software
encode the first decoded difference was at 60, **eleven frames earlier**.
Checking just the changed positions would also miss 34 later ones.
These are exact sample changes, not necessarily visible.

## Control

Use the [same two packages and clock](../cue.md) but a **different**
renderer and encoder. This is a CPU diagnostic, not the NVENC result,
a causal isolation of encoder internals or a speed measurement. The
hardware record retained whole-clip hashes and per-frame errors, not
per-frame source and reconstruction identities. Don't backfill those
from a later run, an equal key, a PSNR value or an assumed GOP.

[Inputs and results](reconstruction.json.gz) at 1920×1080, 331 positions
at 30 Hz. Raster every position with the one-step CPU overlay on black,
round each premultiplied display channel to RGB24 and convert to
limited-range BT.709 NV12 with FFmpeg. Only [71,146) changes in those
NV12 bytes. There are 104 distinct source pictures per cut, none new.
All 55 poses at [70,125) are byte-identical to the revised [92,147).

Software HEVC, x265 medium, CRF 23 or QP 23. These are different
encoder modes, not matched quality. Force a closed group every 60
positions. The [probe](../cue_reconstruction.py) checks exact PTS,
locates each frame's own packet and reads its VCL NAL unit type. All
four files have IDR_N_LP (type 20) at 0, 60, 120, 180, 240 and 300.
Use presentation order, not packet order. A separate repeat check
against the first run at `af525de29` reproduced all four file hashes
and the picture digests. Only the run with sample differences is archived.

| Mode | Decoded changes | Unchanged source but changed decode | New distinct decoded pictures |
|---|---|---|---:|
| CRF | [60,180) | [60,71) and [146,180) | 86 |
| QP | [69,180) | [69,71) and [146,180) | 94 |

**None of the 55 relocated poses retained the same decode at the new
position**, in either mode. New distinct counts compare the revision
against the entire first decode, regardless of position. The unchanged
suffix from 180 onward in this pair is an observation, not a general
rule about resets or a test of packet splicing.

Within each version there were 227 adjacent source holds. On CRF,
42 of those changed on decode in the original and 48 in the edit;
on QP, 170 and 154. Even on identical inputs the number of held
decodes depends on encoding settings.

## Magnitude outside the edit

Compare the two decodes, *not* their errors against the source. Count
Y, U and V sample locations separately (3,110,400 codes per position).
RMS pools squared differences over all those codes and every position
in the interval, including exact matches.

| Mode and interval | Changed positions | Changed codes | Peak difference | RMS in codes |
|---|---:|---:|---:|---:|
| CRF [0,71) | 11 | 486,475 | 10 | 0.06954 |
| QP [0,71) | 2 | 5,129 | 2 | 0.00483 |
| CRF [146,331) | 34 | 3,021,688 | 26 | 0.13592 |
| QP [146,331) | 34 | 2,852,595 | 29 | 0.13570 |

For each trial the archive has paired [source, decoded] SHA-256s and
VCL types by version, and `differences` (changed sample count, peak,
sum of squares by position). A change in any sample falsifies exact
equality. Neither a low average nor a high peak decides visual quality.

## Reproduce

Linux release at `7d2236517` with the locked narration blob, built
`palladion`, `palladiond`, `pld-ir` and `pld-picture-pairs`. No synthesis.
Use a new scratch directory and retain no rendered films in the repo.

```sh
tools/env python3 -B - "$SCRATCH/paired.rgb.gz" <<'PY'
import gzip, shutil, subprocess, sys
from perf.c11 import cue, revision, suite

shot = revision._shot("unroll")
versions, streams = [], []
with suite.private_build(shot) as (root, script, env), gzip.open(sys.argv[1], "xb", compresslevel=1) as output:
    for phase in ("first", "edit"):
        args = revision._phase_args(shot, script, phase)
        info, keys = suite._build(shot, script, root/phase, env, args=args)
        versions.append(info)
        streams.append(keys)
        with subprocess.Popen([suite.BIN/"pld-picture-pairs", root/phase/"scene.pldn", "rgb24"],
                              env=env, stdout=subprocess.PIPE) as proc:
            shutil.copyfileobj(proc.stdout, output)
            assert proc.wait() == 0
    cue.check_pair(versions, streams, shot["edit_sha256"])
PY
```

Use the checkout containing this document (`40e5042b3` or later)
for the CPU codec step, not the earlier RGB producer pin.
It needs NumPy and an FFmpeg with libx265
(recorded: FFmpeg 9.0.1, x265 4.2+1-e444744, arm64). The repository
FFmpeg lacks that encoder. A different toolchain is a new trial, not
a promise of bit identity.

```sh
python3 -B -m perf.c11.cue_reconstruction "$SCRATCH/paired.rgb.gz" "$SCRATCH/control.json.gz"
```
