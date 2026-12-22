# When hitting the frame cache is slower than redrawing

This vertex_form campaign predates Noto Serif. The rider edit still
exists, but a rebuild changes the frame keys of the title. See the
[versioned input comparison](screen30/noto/README.md).

On a second NVIDIA L4, **ignore the disk cache for this shot**. Even
reading without writing lost about a second per edit. This measures
a policy choice, including uploads, lookups and the rendering avoided,
not a device's I/O speed. It says nothing about retained GPU data, reuse
of encoded chunks, expensive 3D frames or another host.

One development shot: vertex_form, 522 positions at 60 Hz, silent HEVC,
1920×1080, master-1080p, one shutter step. A rider endpoint changes
positions 391–521. The edit has 487 distinct keys, 391 shared with the
original. Each take starts a fresh daemon and empty cache, then reuses
both for the edit. OS and driver caches were not reset. Python launch
through file close, including build and encoder drain. The figures in
seconds are medians of mirrored pair means. Rates use all delivered
positions divided by the total wall time, **not** those medians.

[Transferring this choice to the mini](metal/README.md) kept the
two-file winner but reversed the edit-only result.

## Original and one edit

Four takes per policy (two rotations and their mirrors):

| Policy | Original (s) | Edit (s) | Both (s) | Positions/s over both |
|---|---:|---:|---:|---:|
| Cache off | 2.209 | 1.779 | 3.988 | 261.8 |
| Read and write both times | 3.986 | 3.379 | 7.365 | 141.8 |

Direct originals: 2,088 positions / 8.835 s = **236.3 positions/s**.
For one additional direct original, the file was ready at 2.182 s,
and local verification finished at **12.603 s** (41.4 positions/s).
The 10.421 s difference includes reading the reports, decoding for
timestamps and again for a picture digest, and hashing the file. It is
not GPU time. The encode job reported 1.445 s inside that 2.182 s,
zero frame bytes read on CPU and zero host barriers. One measurement
through verification gives no estimate of its run-to-run variation.

## Separating reads and writes

The first experiment changed both. A new sitting wrote the original in
**every** arm. Six edits per policy (three rotations and their mirrors):

| Edit policy | Typical (s) | Raw min–max (s) | Positions/s | Rendered | Cached | Repeated |
|---|---:|---:|---:|---:|---:|---:|
| Ignore cache | 1.785 | 1.779–1.845 | 290.7 | 487 | 0 | 35 |
| Read only | 2.807 | 2.742–2.869 | 185.6 | 96 | 391 | 35 |
| Read and write | 3.630 | 3.047–4.213 | 150.2 | 96 | 391 | 35 |

Read only cost **57.3%** more than ignoring the cache; adding writes
cost **29.3%** more than read only. Across the three mirrored blocks
the respective extra times were 1.006–1.023 s and 0.326–0.837 s.
These are observed ranges, not confidence intervals. All six read-only
edits avoided the 391 draws with zero cache readbacks. Adding writes
read back 796,262,400 bytes per edit; the shared seeding policy read
back 4,031,078,400 bytes per original. Do not subtract numbers across
sittings: even the common policy's times varied.

## Record (2026-12-15)

Both experiments used the same daemon binary, boot and Vulkan driver
615.71.10. Gate runs were clean; timed runs were booked alone, validation
off, no GPU applications at sample boundaries and zero stolen CPU ticks.
Each had a separate same-pin validation run. All 53 measured files had
one of two SHA-256s, one for each version, and agreed on decoded pixels
and ordered keys within each version. This is delivery parity, not a
test of the renderer against an independent visual reference.

| Pin | Validated check | Timed run | Accepted takes |
|---|---|---|---:|
| d42730616 | 20261215-132115-c11-pilot-d427306-30849 | 20261215-132629-c11-pilot-d427306-45813 | 8/8 |
| fe4a2f2bf | 20261215-141751-c11-pilot-fe4a2f2-64531 | 20261215-141936-c11-pilot-fe4a2f2-12234 | 18/18 |

Earlier check 20261215-131122-c11-pilot-d427306-8465 stopped before
rendering on the load left by the build. It contributes no time.
Reproduce with the [collection commands](README.md#one-paired-revision)
from those gate records. The collected observations digests, in order:

- `c41a3e69d88c952f90e7cf722cc91e034189f5c090e141669215ebc79d57e555`
- `43fb5ef33a34f53e1dc08bf2ef80dfbe0fc29f439e1582672c838f4a6d28f501`
