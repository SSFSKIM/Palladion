# Direct FFV1 publication and the cost of checking old bytes

Private CPU experiments, not product timings. Files live in
`cpp/media/tests/delivery/`. Single video track, level 3 CRC, 10×10,
1920×1080, 30/1, cut 6, 1 ms ticks. No audio, VFR, arbitrary Matroska,
crash recovery or general FFV1 support. No changes to render keys.

## Single forward pass, complete old-file check

At `c940cd9fb`, `delivery.publish` accepts a verified seed SHA-256 and
profile, plan (one set of slice ordinals per part), one dictionary of
complete replacement slices per position, expected tight frame hashes,
output path and layout. The dictionary must match that part's plan, from
its first picture through the last, not a union across parts. An empty
part uses empty dictionaries. Planning remains upstream, including every
clear, hold and refusal. The supplier must be pinned to the seed codec
configuration separately; profile comparison is not a general proof about
how arbitrary bytes were encoded.

Pinned libavformat opens the completed seed with a forward-only AVIO,
hashing every byte including suffix. Read one packet, split backwards by
the 24-bit lengths, substitute complete slices including trailers, and
write directly to Matroska under a private name. The muxer writes its own
cues, seeks back to finish, drains and closes. Check the closed file on
**one forward read**, decoding every packet twice: continuous, and also
with a new single-thread FFV1 decoder at each cut using only the track
configuration. This proves independent decoding of each packet sequence,
not standalone Matroska packaging of separate part files. Both paths
convert BGRA to tight RGBA including alpha, or interleave YUV420P into
tight NV12, and compare SHA-256 against independent fresh outputs. Check
PTS, keys, count, extent, rate, profile including colour tags and codec
private data, ordered packet digests, all closes; only then hard-link
without overwrite. No intermediate compressed mux, remux child, or old
raw frame. No fsync or durability claim. Full fresh truth is supplied
by this experiment, not free on a production edit.

The packet source for this **mux comparison** was the advisor's verified
`695265c2a` Worker edit (physics 612–629), reading that entire file once
to extract just the selected 17/18/17 slices per position. The checked
packets of the new file match that reference, not just the decoded
pictures. This control isolates assembly and does not establish a live
encoder's costs. The independent ffprobe audit of final and reference
runs after publication and outside the following counters.

| Logical bytes per edit | RGBA | NV12 |
|---|---:|---:|
| Seed read, including metadata | 2,601,535 | 2,224,068 |
| Supplier control read | 2,571,671 | 2,212,481 |
| Retained packet payload | 1,972,334 | 1,744,101 |
| Supplied packet payload | 598,523 | 467,558 |
| Written incl. overwrites | 2,572,183 | 2,213,001 |
| Final size = checked read | 2,571,671 | 2,212,481 |
| Peak counted join payload | 539,928 | 454,156 |

Respectively 40/32 seed read calls (incl. EOF), 42/37 writes and two
seeks per file. Join payload counts the current seed packet, supplied
slice lengths, Python join and C copy, **not** total memory. Additional
storage includes codec state, mux cluster and cues, Python objects,
verification decoders, supplier, 64 KiB AVIO buffers and metadata.
Process high water across both Worker layouts was 73,676 KiB. At this pin
two ordered packet digest lists grow with frame count; the later probe
uses SHA-256 over fixed-width ordered packet hashes instead. No constant
RSS claim: e.g. cue tables, input plan and expected hashes still grow.

Separate 20-frame synthetic controls at `10c9df301`: empty, sparse,
alternating and all-slice masks with a two-position tail. A third encode
blackens unused regions as supplier. Both layouts matched independent
fresh packets and original tight bytes. NV12 refused wrong seed, missing
slot, truncated slice and swapped slots with no published file. Peak child
RSS across synthetic commands was 335,504 KiB (larger than the 256 MiB
initial estimate); this includes dense ffmpeg controls, not the bridge.

## What can be skipped?

If the question is “does the file **now** have the expected digest?”,
two equal-length inputs differing at an unread byte yield the same
observations to the checker. No seed-time hash, authenticated tree, stat
check or immutable naming convention distinguishes them. Read everything
or rely on an independently enforced storage guarantee. A prior digest
is not evidence of the current contents of an ordinary mutable file.

A different question is “did every byte used for this output match the
verified original?” Keep a trusted seed-time root with the provenance,
not a self-reported checksum alongside mutable payloads. A part digest
works for copying that **entire** part. If some slices change, checking
a single part digest still needs the replaced old bytes. The smallest
unit here that is selected as a whole is one ordinal's history in a part.

### Proposed narrower commitment

`history.py` captures a sidecar during one forward pass over the verified
original. For a real producer the same tap belongs in cold verification;
here it has to read the entire seed again. An authenticated root **retained
by the original job** binds:

* the 56-byte version/extent/count/profile header, exact first 4 KiB
  (all bytes available to libav at header open) and whole original SHA-256;
* one offset per packet and all 100 slice lengths in order (308 bytes per
  position). Pinned unlaced Matroska track 1 only: `AVPacket.pos+4`, not a
  portable guarantee. Refuse a malformed index or any failed lookup;
* 100 SHA-256 digests per part, each over one ordinal's complete slices
  in order, with lengths bound above, including short final parts.

Index = 56 + 308N + 3,200 ceil(N/6) bytes plus a trusted 32-byte root.
For 18 pictures that is 15,200 bytes plus root, versus 57,600 for one
digest per slice per position before locators. For the 1,110, 360 and
1,439-position films at `39794df1d`, 485 parts in all, it is 2,448,140
bytes plus three roots. Not a read saving by itself: the capture also
hashes every compressed slice in addition to file identity, opens the
index and writes it. Do **not** obtain the root by re-reading mutable
inputs on revision. Retain the old identity and root under the same
provenance as the verified original, including its keys, settings and
trusted encoder profile. No extra storage authority but more trusted
producer logic. The job consumes this as a separate artifact, not a
substitute for a whole-file integrity check.

At revision hold one part's sidecar records and 100 running digests.
Validate each used history at its end; validate the root before checking
or linking the closed output. A private file can have been written in
full when a late check fails; discard and charge it. The script uses
trusted test inputs, including trusted metadata until final validation,
not hostile bitstreams. The choice of which histories to replace is
still an independent proof, not authorized by old-byte digests.

Compare the same history guarantee in three modes. All pay for the
sidecar and a separate 4 KiB header read even if the first extent also
touches it. Forward reads everything in 64 KiB chunks. Exact requests
only maximal retained runs within each packet. Pages bridges gaps that
contain no complete untouched 4 KiB page. Calls refer to actual read or
pread requests, pages to the union of addressed file pages, **not**
physical device traffic or simulated readahead. Separately compare the
strict unindexed direct pass; it authenticates even discarded bytes and
does not read a second header.

Even perfect skips cannot save more than 629,201 B RGBA / 479,967 B
NV12 in this fixture while retained bytes still come from the seed:
8.1% / 7.2% of seed read + writes + checked final read. That omits the
index, supplier and computation. At `48564cf25` the separate live
integration removed the supplier-control read but still read **and**
wrote a full raw atlas (26,873,856 B RGBA / 10,077,696 B NV12 each).
Those transfers are the larger target.

## CPU-side interfaces to the last GPU pass

1. `9d8ae0f49:cpp/media/tests/sparse/live.c` adds `supply_tiles` to
   `48564cf25`'s single-thread encoder. It accepts the original 64×4
   tile-major strip directly. Caller validates `source[81*slots]` as a
   permutation: entry `81*ordinal + 3*row + col` gives the global strip
   tile. Scatter from that strip into the slot's writable AVFrame in one
   pass, swapping R/B or separating U/V. All tile luma precedes all
   chroma. No intermediate row-major atlas. If the part atlas otherwise
   covered exactly the 312 selected slice-positions, this removes a raw
   staging write and reread (25,878,528 bytes each for RGBA, 9,704,448
   for NV12); there is still a CPU read of the strip and a write into
   codec input. Does not reduce GPU readback by itself.
2. `borrow.c`: if a finish pass can produce BGRA or planar YUV420P, use
   one contiguous readback allocation per picture, arranged as complete
   192×108 blocks. A read-only AVBufferRef borrows each slice; the release
   callback, not the caller's AVFrame lifetime, governs reuse. The
   producer keeps its own hold until it has submitted every slot.
   The CPU simulation compares a second bank of conventional atlas
   encoders. It checks encoded bytes and slot release counts, not the
   absence of internal codec copies, DMA costs or access speed on mapped
   GPU memory. The simulation has no GPU, shader, engine build or changes
   to the staging layout used as the independent decoded oracle.

The GPU version would need a **different output address** per strip tile,
not different samples. For colour keep the same rounded byte decision and
alpha, change byte order when packing. For 4:2:0 keep the input UNORM
rounding, chroma siting, sum order and code conversion. In particular,
do not change chroma averaging to use unquantized renderer output.
Use the existing `supply_tiles` control for comparison. Direct scatter
may lose on additional GPU work, memory access from CPU, padding,
copy/compute overlap, or holds that delay a frame slot. No prediction of
native latency follows from counting host copies.

## Reproduction

On the assigned engineering CPU turn only, Linux through tools/on and
the locked FFmpeg install. `nice -n18 bash cpp/media/tests/delivery/probe.sh`
in the named checkout for the synthetic seed. Add `--real` to substitute
the verified Worker fixture; `--tiles` and `--leases` add the independent
CPU simulations. These later options require the matching bridge and
Python pair, not the live integration's older two-file pin.
The real fixture uses private `handoff/{rgba,nv12}/` folders containing
`worker-seed.mkv`, `worker-edit.mkv`, `fresh.sha256` (one tight digest
per line), and `plan.json` (three lists of marked indices from the
Worker cell sets). Original manifest SHA-256:
`d74a02a5911a06f993ba10878f2b0a29e4ca6e18e990e6175fdfb0e2f5630ee9`.
These are ephemeral inputs, not checked-in fixtures. Regenerating them
using `695265c2a` requires fresh trusted seed identities in the driver
since container identifiers can change. Run only with one's own
verified outputs and an empty private runtime.
