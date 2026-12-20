# What the direct packet actually reuses

Private CPU handoff at `5ee3e016c`, [direct receipts](../../../../docs/doperpowers/ledgers/2026-12-20-classroom-joint/direct.counts)
in `15fdb32cc`. Use the two **direct** pairs, not the sector geometry
bills in the same file. Each covers 16,200 stratified pixel addresses,
two successive Screen frames and eight poses per frame (259,200
records per pair), paired by phase with Classroom 59/60. This is not
an exhaustive frame, native transport, render-key proposal or timing.

[The codec](beam_wire.h) receives x-major coordinates, the ordered
eight binary16 words from stock, the stock owner and direct transmission
type at each instant, and ordered signed binary64 fans for Boundary
only. A jump through the anchor can give the same fan count as a flat
field. Never infer type from area, owner or list size. Neither sender
nor receiver needs the reference cell partition or its eligibility.
Both ends use the same private header; the framing is also shared by
the earlier literal control and does not negotiate versions.

| Charge, bytes | Illustration 200/201 | Linearity 535/536 |
|---|---:|---:|
| File header + site count | 20 | 20 |
| Address gaps + shared site selectors | 38,356 | 38,356 |
| Stock half-word stream | 240,217 | 47,593 |
| Stock owner stream | 39,304 | 8,710 |
| Additional type words | 2,108 | 4,140 |
| Fan counts, tokens and literals | 96,276 | 38,948 |
| **File** | **416,281** | **137,767** |
| Named encoder output peak, including growth | 777,600 | 259,200 |
| Named decoded output, including vectors | 12,976,840 | 12,767,320 |

The literal stock fields alone would occupy 5,184,000 bytes per pair;
the fans alone 405,640 and 196,120 bytes. Those are independent payload
baselines, not reads saved. Encoding incurred 259,200 and 0 growth-copy
bytes, 55,437 and 18,262 scalar table probes, 2,723 and 1,197 ordered fan
comparisons. Named scratch is 352 bytes for encode and 312 for decode,
besides input/output, file staging, scalar locals and allocator overhead.
The materialized receiver is **larger** than the packet. A streaming or
random-access receiver would need a separate lifetime and index bill.

**No complete Boundary list was reused at a site** in either pair.
All 3,658 and 1,950 occurrences carried geometry; 139 and 55 were packed
opaque, 133 and 34 packed clear. The geometry savings came from exact
scalar reuse and special values within sites. Do not extrapolate from
the many zero/constant records to temporal coherence of moving cuts.

There is a useful bound on the converse. Each pair has 226,800 adjacent
within-exposure comparisons (ignore the inter-frame boundary). Every
raw/owner change requires an update; literals and opening writes can
overcount. In these receipts Zero was always packed opaque and Constant
never was. Thus any Zero ↔ Constant change already costs a raw update.
Charge two more comparisons per Boundary occurrence. Subtracting these
charges leaves **at least 188,358 and 217,622 identical adjacent direct
records**. These are conservative lower bounds on source identity,
not saved geometry discovery or shading. A moving view can change even
when the complete Screen record holds. Probe actual motion reuse by
carrying immutable source records and independently measuring changed
addresses, changed poses, and the cost of proving each omission.

The final direct audit matched every stock word, owner and type. A
separate whole-owner disagreement on zoom in `11343b8dd` disappeared
after the axis tie fix. On the two direct pairs, whole-area shading
alone missed 28 and 15 rounded base jumps; guarded and full signed-area
integration missed none. The packet is identical across shading arms.
