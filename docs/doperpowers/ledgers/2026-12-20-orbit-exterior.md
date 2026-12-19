# Can the compressed seed supply just the missing exterior?

**The [synthetic BGRA trial](#closed-file-result) passed:** invert the
private FFV1 relocation into a small *old* decoder, before patching.
This could keep the narrow renderer bound **and** avoid reconstructing
49,766,400 old RGBA-equivalent bytes to supply 1,769,472. It cannot
avoid the final full decodes. The following deduction motivated the
trial; there is no measured speed gain or support for default MKVs.

## Why the forward result alone doesn't prove the inverse

In `82240d093:cpp/media/tests/delivery/groups.py`, `calibrate`
derives actual local prefixes per square shape, position within that
square and key/nonkey phase from contrasting histories. `relocate`
preserves all bytes after the known prefix through the end of the
entropy payload and replaces the prefix and eight-byte trailer.
`exercise` compared the resulting slice hashes to a separately encoded
dense pattern. The [grouped receipt](2026-12-17-ffv1-grid.md) includes
1,859 such slice comparisons for changing assignments at grid 450
per layout. For those equalities, the residual of the dense slice is
therefore also the miniature's residual. Restoring the original local
prefix, size, zero status and CRC recovers its exact bytes. That
implication is about these matched **encoded** slices.

It doesn't prove a miniature **decoder** accepts their assembled
packets, that arbitrary inputs have the same decomposition, or that
the phase flags and decoder configuration are right. In particular,
`grid.c` sets AV_CODEC_FLAG_GLOBAL_HEADER on the muxed control;
`mini.c:start_group` opens a bare encoder. A decodable small stream
needs its **own** valid FFV1 configuration, not full-picture CodecPrivate
with smaller dimensions pasted on. Calibrate against real closed small
files first. The lengths alone in `sparse/packet_bank.c` are insufficient:
use verified local bytes, not just a guessed two-byte prefix or the
old destination's coordinates.

## A concrete discriminator without rendering a sphere

For [the single-position orbit edit](2026-12-20-orbit-file.md), use
450 histories, 30 columns of 64×72. Dense ordinals below correspond
to the scratch decoder's 0…15 in row order:

    290 291 292 293
    320 321 322 323
    350 351 352 353
    380 381 382 383

Exactly one 4×4 packet per phase. On the **old** side select these
16 slices from each of positions 48…53. Split all 450 via the checked
size walk; require matching profile, source prefix, length, status
and CRC. Rebuild the small headers including the picture-opening
bits at local ordinal zero (global 290 is not the first slice).
Keep this permutation fixed for all six pictures. The 256×288 local
image has global origin (1280,648). At 51 replace local
[16,224) × [56,280) **only** in a separate new-encoder input.
For 420 the local chroma sample rectangle is [8,112) × [28,140).
Never feed edited pixels or edited packets into the old decoder.
Even the four slices fully covered at 51 (321,322,351,352) may
need their **old** state to recover 52 and 53. Never start at 51.

A reproducible test source already exists: `grid.c:pattern`, version
10, positions 0…5 stand in for phases 48…53, dense vs the existing
`mini.c:packet_group` with exactly the IDs above. Nominal local
codec time base 1/30 as in the controls, one thread, v3 Rice, CRC;
separate 60 Hz check at assembly. Require byte equality of **all six
reconstructed small packets** against independent small encodes, then
actual isolated small decoding against the corresponding dense crop
including alpha or both chroma planes. Change only the phase-3 patch
(e.g. XOR 1 on every component there) in the independent fresh source.
Require forward replacement, complete file close, packet equality
and reset/continuous raw parity. Repack plane order explicitly;
the published bank expects 64×4 RGBA or NV12 cells, not planar AVFrames.
A validation control swaps 290 and 291 for all six phases and rebuilds
valid local CRCs. It must fail the spatial comparison even if the
decoder reports success. Reject phase-3 restart, incorrect global
header and wrong-version source independently. No original assets or
device needed. One serial FFmpeg-library TU; stage full truth and
closed checks separately. The trial below kept two small decoders,
one for the correct history and one for the swapped control.

## Exactness and cost boundary

* A successful small decode isn't a proof of the exterior. For the
  trial, price the independent full reference explicitly. To omit it
  at revision time without trusting the new inverse, derive per-ordinal
  ordered **raw history** commitments during the first verified full
  decode, bound to its authenticated identity, profile, layout,
  coordinates, positions and true length. Compare recovered **old**
  bytes before accepting the candidate. A full-frame digest alone
  cannot verify this subset. Don't trust a replaceable neighboring
  file as the root. At 32 bytes per history that's 14,400 B per
  six-position cut for arbitrary future masks (144,000 B/s at 60 Hz),
  plus binding/index storage and a complete extra raw hashing traversal.
  Storing only 512 B for these 16 histories presumes advance knowledge
  of the edit and isn't a fair general control. Populate successor
  commitments at the new complete verification. The strict old-file
  scan, all output I/O and fresh audit are separate.
* Incremental GPU input at 51 remains 186,368 B RGBA. Six small old
  pictures yield 1,769,472 B, 28.125× less logical decoded data than
  full old decode. But **including** the two new full checks on the
  same six positions changes 149,299,200 B to 101,302,272 B, only
  1.47× in decoded bytes. Charging two cold full checks too gives
  1.24×; more unaffected footage shrinks the ratio further. Count
  96 inverse relocations, six small packet decodes, copy/patch,
  six small encodes and 96 forward relocations plus all 450-slice
  packet handling. Full-file CRC/digest, proof and delivery work
  don't scale with the patch. No such factor is a speedup.
* If the renderer already produces all 16 histories cheaply, **omit
  the inverse**. It competes with just 1,583,104 extra GPU transfer
  bytes plus obtaining those pixels at the right poses. The case for
  the inverse is expensive reconstruction of otherwise unchanged
  coverage, not byte counts alone. If the native shape/config test
  fails, use full old lossless decode or complete fresh support.

## Pair the geometry and codec controls

For the **isolated** edit, gpu-driven-rendering's analytical extension
(channel addfe70d:189, 352 grid strips) prices the wider 450 rectangle
at 532,544 triangles per pose. If regeneration must provide all six
inputs, that is 25,562,112 submitted triangles at eight steps each,
vs 1,655,296 for the original #51 support alone. This comparison
does not apply when other freshly rendered phases are already needed.
**Both** old-decode arms could omit the same 23,906,816 triangles.
The inverse earns no further triangle saving over ordinary old decode.
Use the latter first as the simpler control, then isolate the cost
of building and verifying small packets. The CPU mesh evidence in
`f7bb131cc:docs/doperpowers/ledgers/2026-12-20-orbit-edit.md` checks
16,216,064 exterior pixel-steps for #51, not RGBA or temporal identity;
leaving x<1400 stale missed 391 of 394 opening draw changes. Preserve
that negative control even if only colour is being delivered.

## Closed-file result

**Promote this specific inverse as a comparison against full old
decode.** At `20f2577e7:cpp/media/tests/delivery/orbit_inverse.c`
the reconstructed packets were byte-identical to **all six** packets
from an independent direct 256×288 encode. A new FFV1 decoder decoded
the reconstructed packets, not their oracle, into exactly the generated
crop including variable alpha. Replacing just the phase-3 rectangle
then running the existing forward bank produced the same ordered
packet SHA-256 commitment and all six tight RGBA picture hashes as
a fresh 1920×1080 edit. The prior compressed packet **changed at
phases 4 and 5** too, even though their raw images didn't change.
Copying those old packets is not equivalent to fresh encoding.

One serial untimed Linux CPU run, pinned FFmpeg libraries, one
translation unit and one process sequentially at nice 18, 1 GiB
address-space cap. For reproduction on an assigned lane, compile
the pin with `cc -std=c11 -O1 -Wall -Wextra`, include and lib/rpath
from the resolved pinned FFmpeg prefix, link `-lavformat -lavcodec
-lavutil`, execute without arguments in a new empty scratch directory.
The driver creates four files and refuses existing names. No engine,
GPU, native W-3d colour, audio, seeking, scheduling or throughput test.
Only BGRA, 8-bit, 60 Hz, v3 Rice, CRC, 30×15 slices and a single
six-frame reset interval. The 16-slice local configuration came from
the independently closed small control, **not** from the large track.
The inverse used only old full packet bytes for the relocated slices,
including each local header from the corresponding top-left 4×4
coordinates on that same phase. The small file supplied parameters
and comparison bytes; it is not a decoded source for the edit.

| Phase | PTS (ms) | Inverse packet B | Wrong bytes with swapped slots | Joined packet identical to old |
|---:|---:|---:|---:|---|
| 0 | 0 | 149,234 | 36,864 | yes |
| 1 | 17 | 160,429 | 36,864 | yes |
| 2 | 33 | 163,594 | 36,864 | yes |
| 3 | 50 | 169,655 | 36,864 | no |
| 4 | 67 | 173,600 | 36,864 | no |
| 5 | 83 | 172,302 | 36,864 | no |

Negative: swap 290↔291 consistently through all six, keeping valid
lengths, status, CRC and phase history. The isolated decoder reported
no errors yet every byte of both 64×72 BGRA slices was wrong on
every phase. The pixel comparison caught it. Integrity of the packet
is not a spatial certificate. No wrong-configuration or arbitrary
phase restart tests ran in this trial.

Seed 28,151,402 B; direct small file 989,473 B (988,814 payload);
fresh and candidate each 28,153,475 B. The candidate copied 27,161,779
payload bytes and supplied 990,995 in the selected ordinals, including
re-encoded equal prefixes. These sum to 28,152,774 B plus 701 container
bytes. Same size does **not** mean identical container bytes. The
edit rechecked the complete old file against its verified digest.
Each full-sized closed file passed the existing rate checker (track
description, 16,666,666 ns DefaultDuration, PTS/DTS, flags, 100 ms end,
two fresh decode contexts). With one interval the two decoder paths
have the same reset; no cross-cut robustness follows. Peak RSS 311,820
KiB across the whole process including oracles, not an incremental
budget. No measurement of an old full decode vs inverse speed.

Compiler diagnostic on the tested pin: GCC `-Wstringop-overread` at
the three `verify` calls attributed 9/10/9-byte regions to a 192-byte
read. Those sizes match the **first** argument's file-name literals
including NUL. Source audit: argument two is always `original` or
`revised`, each a 6×32-byte `Truth` filled by six `input_sha` calls;
only that pointer is used for the six 32-byte comparisons. The name
passes separately to the file opener. No short truth input identified.
No change to the tested TU or post-handoff rerun.
