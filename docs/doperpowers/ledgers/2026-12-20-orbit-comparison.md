# One sphere correction through the complete W-3d master

**Integrate the ordinary old cut decoder first. Drop the inverse from
the single-edit critical path.** Both can use just the new patch from
the renderer. With two closed-file decodes per publication the inverse
saves only **1.19% of decoded pixels across a 120-picture original and
edit**. It saves no file I/O, rasterization or readback over the ordinary
decoder. There is no evidence for a material wall win here. This is a
selection decision under the work model below, not a timing result.

The reusable piece is [an undo check](#no-extra-cold-pass): prove the
new exterior with the old *whole-frame* digest during the required
closed check. No need for a cold index of every possible raw history.
Private source analysis and an [integrated, **uncompiled** comparison](#file-only-discriminator).
Only the [six-picture synthetic trial](2026-12-20-orbit-exterior.md#closed-file-result)
ran. At `ff3c9a0e3` full decoders verified closed files; **neither** a
matched full supplier run nor any W-3d colour/file pair was measured.

## Match the actual render

At `eb0e9bf07:perf/tools/w3d/`, `include/palladion/perf/w3d.h:24–29`
gives 120 frames, 60 Hz, eight steps, half shutter. Use 1920×1080,
four samples, AgX, sRGB, absolute #51. Compare the same old and new
snapshots, backend, preset, resource and render epochs on every arm.
Only #51 lowers the sphere and its label by .125 m for every pose.
Match `1b1a861f3:docs/doperpowers/ledgers/2026-12-20-orbit-label.cpp:111–162`:
use the default **120**-frame source and subtract `.125f` from
element 14 of the existing float matrices of draw 4 and card 8
(zero-based), not from doubles before narrowing. Verify every other
position's exact inputs. Colour only; no credit for pick, audio or
hardware HEVC. Two traps:

* The 60-frame archived replay is **not** a prefix of that picture
  sequence. `tools/pld_w3d.cpp:318–320` sets the workload length;
  `src/w3d.cpp:487–488` divides progress by it. At #51 step zero the
  bar ends at x≈1605.92 for 60 vs 822.96 for 120, below either patch.
  Even the six-picture control must extract [48,54) from the **same**
  parent, not build a new workload of length six. In the full movie
  the cut is 800…900 ms, #51 at 850 ms; in the excerpt 0…100 and 50.
* The display card moves with the sphere (`src/w3d.cpp:338–343,378–383`).
  The checked CPU mesh case removed cards and overlay on **both** sides.
  Its [rectangle](2026-12-20-orbit-file.md) is not a licence for the
  complete shot. For a proposed full-scene rectangle
  [1296,1472) × [632,928), require actual projected padded glyph quads,
  sphere, disocclusion, reconstruction and output reach at all poses
  on both sides, including guards. Reject on missing proof, nonlocal
  effects or any geometry/phase mismatch. The label study's proposed
  223,296 mesh inputs per pose plus glyphs would apply to **both**
  suppliers if its geometry checks pass. A global change to
  `sphere_centre` also edits other frames; it isn't this workload.

The proposed rectangle is 52,096 pixels, 208,384 tight RGBA bytes.
At grid 450 take 15 real histories plus one **actual unchanged**
history, in increasing order as required by `packet_bank.c:292–299`:

    260 261 262 290 | 291 292 320 321 | 322 350 351 352 | 380 381 382 383

The bars separate miniature rows, **not** screen rows. For slot k,
screen origin = (64 × (id mod 30), 72 × floor(id/30)); local origin
= (64 × (k mod 4), 72 × floor(k/4)). The three useful columns contribute
48+64+64 pixels; the five rows contribute 16+72+72+72+64. Last slot
383 contributes none. Preserve all of it and check its re-encoded
fragments against the old ones. Gather by absolute coordinates; never
use the contiguous miniature crop from `orbit_inverse.c:169–191`.
Both arms use the **same** 16, in the **same** order on all six
positions. This mapping hasn't been tested. The mesh-only witness
instead uses the existing 16 and 186,368 B patch.

## What the inverse would have to beat

Each arm starts empty. Give each its own identical dense cold policy
and successful verified original; charge the real render, transfer,
encode, flush, mux, verification, retained evidence and publication.
Keep a full fresh edit as parity and economic control (including a
strong ordinary sink comparison; the stock FFV1 arguments don't fix
this profile). Also compare fresh reconstruction of the six active
regions if already available. Don't debit one arm with a fresh oracle
and give the other one the pixels. Do not give either a decoded cache.

For the matched supplier comparison pin the private 60 Hz FFV1 v3
BGRA Rice/CRC 30×15 grid with keys every six. Use the same library,
one decoder thread per context, CPU budget and memory limit. Read,
check and transfer all old packets **once in order**, with full file
identity through EOF.
Pass clean packets to mux with correct destination clock; scope the
bank to the single cut, local positions 0…5, absolute clock at mux.
No separate seek, extraction file, extra input scan or 120-picture
old decode. Keep donor packets alive until their last consumer.

* **Full:** start one strict decoder at #48 using the old track;
  consume six packets directly, pull only the 16 regions into the
  bank, release each picture. No whole-frame RGBA copy or extra
  six tight hashes just to use this supplier. It has the same old
  file check and closed output proof as inverse.
* **Inverse:** additionally split six × 450 fragments as in the trial,
  check sources and local header donors, relocate 96 into six small
  packets, decode all six in order with the matching 256×288 track
  configuration. Count setup, lengths, CRCs, copies, draining and
  memory. Supply valid local parameters independently, e.g. charge
  the matching small encoder configuration; don't use the fresh
  oracle file for free. The tested trial used an actual small file.
* **Both:** 1,769,472 B bank input including old exterior, six mini
  encodes, 96 forward replacements, identical split/join checks, all
  output packets, cues, drain and close, [strict verification](2026-12-17-ffv1-rates.md)
  and publication. Phases 0–2 warm the encoder; never copy through
  4–5 on the strength of raw equality. Account for failed attempts
  and full restart on a late refusal, including wasted verification.

Let S,T be actual complete old and revised file lengths; W(X) counts
all bytes written to produce X including header rewrites. Logical
revision I/O is **S + W(T) + T**; with cold **W(S) + 2S + W(T) + T**.
For a succession of R revisions add S_prev + W(T) + T each time,
even when the just-verified file is warm. Include manifest/evidence
traffic separately. This is not physical disk traffic. Using only
the six-picture receipt S=28,151,402 and T=28,153,475, at least
84,458,352 B revision and 140,761,156 B pair before rewrites. The
988,814 B miniature payload was constructed **in RAM**; it replaced
none of S. Never multiply those pattern file sizes by 10 or 20.

One continuous plus one cut-reset decode of **every** closed output
on one forward read. For N full positions, one cold and R edits,
each touching one cut, validation produces 2N(1+R) full pictures;
old supplier produces another 6R full or 6R × 16/450 full-equivalents.
At N=120 the check starts 1 continuous + 20 reset contexts per
publication; either supplier adds one context per single-cut edit.
An extra complete audit decode adds N full pictures per file and its
own reads, not a free consumer of the verify pass.
One full picture = 8,294,400 active bytes. No seek/audit decodes in
this table. Dual verification is a private publication cost, not a
claim about the stock sink's policy.

| Scope | Full supplier + verification B | Inverse + verification B | Reduction |
|---|---:|---:|---:|
| 6 excerpt, revision | 149,299,200 | 101,302,272 | 32.15% |
| 60 replay, revision | 1,045,094,400 | 997,097,472 | 4.59% |
| 60 pair or 120 revision | 2,040,422,400 | 1,992,425,472 | 2.35% |
| 120 pair | 4,031,078,400 | 3,983,081,472 | 1.19% |

Even repeating isolated edits indefinitely only approaches the
revision row. To put scale on the rejection, suppose serial service,
mean verification cost v per full picture, ordinary old decode d
per picture. Even a **free** inverse needs 6d ≥ .05(4Nv + 6d) for
a 5% pair saving, i.e. d/v ≥ 2N/57 = 4.21 at 120. That omits every
other cost and assumes none of the six is hidden. The old path
uses the same codec and doesn't even need the full repack/hash.
This is a sensitivity example, not a threshold or wall bound:
atypical content, fast parallel validation, memory pressure or
different verification obligations change the economics.

A reason to reconsider would be **many distinct dirty cuts in one
revision**, not many revisions of this one. With q = dirty positions
after six-frame closure / N, equal decode cost per pixel and free
other work, the pair reduction is q(1−16/450)/(4+q). Even that model
needs q ≥ 180/823 for 5%: five of twenty cuts at 120. Multiple edits
inside one cut don't count twice. The [sustained mesh edit](2026-12-20-orbit-file.md#if-the-sphere-is-changed-throughout-the-cut)
already calls for 19 histories under those bounds; no evidence that
a real five-cut edit fits this decoder.

## Exposed work, not a sum of overlapping clocks

For the portion **after** common planning and GPU submission, use
one serial CPU consumer. Let G be time to producer readiness, U
time until the CPU path is ready to overwrite #51 (prefix packets
0–47, 48–50 bank and old #51), V the remaining service after both
are ready (fence/map/copy, patch, bank, suffix, drain and close).
Then the scheduled
portion is max(G,U) + V, plus the entire post-close check and publish.
Compare max(G,U_full) − max(G,U_small) + V_full − V_small, not six
isolated decoder latencies. If both arrive before G, only post-join
differences count. If G finishes during the prefix, the complete
old-decode difference may be exposed. A blocking wait before starting
the scan gives no such overlap. None was measured in the CPU trial.

Give both the same chance to read/decode 52–53 during any remaining
patch wait. Queue at most three donor packets (actual referenced
allocations), three selected strips (884,736 B), plus witness, codec
and mux state. If over budget, stop prefetch; no hiding with a free
whole-movie queue. No packet 52 may be **encoded** into the new
history before 51, nor can 54 pass it at mux. Don't charge future
decode twice: move that work from V to U and count any new delay
reaching the join. The old digest can advance with demux; no acceptance
until complete. The two closed decoders are serial in `bridge.c:282–295`.
Checking proposed packets during writing is a different verifier,
not an overlap this experiment gets. Budget actual I/O contention,
CPU queues, last producer wait and all release points. After a
successful cold publication the next edit may start; no overlapping
the cold checks with a user revision or hiding work in idle time.

## No extra cold pass

Independent question: without a fresh whole frame at revision time,
how can either supplier prove the exterior, without trusting its
mapping? **Keep the old pixels that the patch overwrites**, not an
index of the rest. Retain the ordered trusted tight RGBA SHA-256s
from cold verification (3,840 B at 120, plus provenance) separately
from the cut seal. The seal alone can't recover them. Bind to the
verified old file, domain, absolute positions, keys and renderer.
Retain the old #51 patch before overwriting, and the exact new
producer patch independently of the bank. Cost 372,736 B together
for mesh or 416,768 B for card, through the #51 closed check. Don't
retain a mapped GPU slot: copy, charge and release after readiness.

Let C be the continuously decoded new picture, P the proven region,
B the old patch from **either** supplier and A the new patch. Require:

1. C[P] equals A byte for byte in absolute order, including alpha.
2. H(C with P replaced by B) equals the trusted old tight digest.
3. The independent reset decode hashes to H(C). Save H(C) as the
   successor truth, contingent on the **entire** publication.

Under the original digest assumption, (2) forces both the exterior
and B to be old. Even a wrong B cannot excuse a wrong exterior.
(1) pins the remaining positions. This proves **the delivered frame**,
not the correctness of unused intermediate pixels, the producer's
bounds, or identity to a fresh encoder's packets. At all other positions
both decodes must match the prior exact truth. The next edit can use
the new whole-frame digest directly; no growing undo chain. Relative
to normal dual hashing, add one 8,294,400 B conversion/hash per edited
picture plus patch checks, not another 995,328,000 B raw hashing pass
on the 120-picture original and every successor or 288,000 B of
per-history digests per file. Late disagreement costs the attempt.

[orbit_witness.inc](../../../cpp/media/tests/delivery/orbit_witness.inc)
uses both existing decoder contexts. The private `rate_check_impl`
in [rate_check.inc](../../../cpp/media/tests/sparse/rate_check.inc)
calls it only at #51 in this comparison, using the old truth and a
scratch successor. **After** success append the new digest to the cut
hash. Every other position goes through `prove`; the ordinary
`pq_rate_check` has no substitution. No bypass of packet, clock,
count, close or whole-file checks. `shot_check` requires the old
domain and 19 unchanged cut commitments before returning a successor.
Keep the strong full alternative of deriving expected truth directly
from checked full old #51 plus patch if cheaper.

A discriminating negative already follows from the archived swap:
at phase 3 the wrong two slots cover [1280,1408) × [648,720).
Only 112 × 16 × 4 = 7,168 of the observed 36,864 wrong bytes can
be overwritten by P in the mesh case. Leave the other **29,696**
wrong, supply correct A and correct B: (1) passes, (2) must fail.
Conversely change just the final patch alpha: (2) can pass, (1)
must fail. Also reject a bad B with correct output, a reset-only
error, and stale old identity. A too-small producer certificate
with matching stale output can pass all three; check it separately
against a fresh matched whole picture. These are derived falsifiers,
not executed tests of the new fragment.

## File-only discriminator

[orbit_revision.inc](../../../cpp/media/tests/delivery/orbit_revision.inc)
is included by the **same single TU** `orbit_inverse.c`. Use the
[earlier compiler recipe](2026-12-20-orbit-exterior.md#closed-file-result)
with **all** private sources from this revision, not a mixture with
the original. The earlier six-picture result belongs to `20f2577e7`
only. The new code and arguments have not been built or run. For a
future authorized CPU comparison, in a new empty scratch directory:

* `--revision OLD.rgba FRESH.rgba REGIONAL.rgba` consumes two separate
  120 × 1920 × 1080 × 4 = 995,328,000 B streams in absolute order
  and one 208,384 B regional result. All tight RGBA8, top row first,
  no header, stride padding or trailing data. Trusted immutable inputs
  outside scratch. Use the exact same render configuration and
  120-frame parent above. Prove provenance, bounds, key schedule and
  independent regional execution outside this file-only probe.
* Absent those inputs, `--revision` alone generates stress colours:
  version 10 at 48–53 (all patch channels XOR 1 at 51), two-frame
  holds with motion elsewhere. This is a synthetic crossing only.

The matching producer is `81efdcad7:docs/doperpowers/ledgers/2026-12-20-orbit-bundle.md`,
using the separate `e4960e866` harness; consumer pin **280755395**.
In the producer's `.inc`, `gather` takes the 704 bytes at
`7680*(632+j)+5184` from Strips **before** splice or fresh render.
This is exactly row j of `shot_strip`'s patch, including alpha.
Require a successful, non-skipped whole producer test, not just
preflight, and the consumer's final **PASS supplied** (not synthetic
or the earlier full-supplier line). Keep the three files from that
same run immutable. The consumer hashes what it reads; it cannot
attest the producer's BLAKE3 log. For example the same wrong exterior
byte in both raw streams can pass file parity. If the bundle moves,
verify the destination against the original logged frame digests.

Producer write, producer re-read and consumer read cost **5,972,593,152 B**
of logical raw file traffic (three times 1,990,864,384), before any
transport, additional identity check or MKV I/O. The producer still
reads back complete graph outputs; 208,384 B is the handoff size,
not measured device traffic. Neither side of this crossing has run.

The probe creates five scratch MKVs. `original` is encoded from the
old source, independently checked and closed. `full` uses only that
seed and the new patch, including the 15+1 mapping. The patch proof
must succeed **before** opening `FRESH` to encode `reference`. Require
exactly #51 different in the full raw sources, all 120 revised tight
hashes, 20 cut commitments and ordered payload commitment equal to
fresh. Recheck `full` twice with the last new alpha or first old red
wrong. Separately encode `exterior` with an alpha error at (1280,576)
outside P in active history 260, not in the checked filler. Require
the exact rejection (patch vs restored digest), not just any error.
Report this full-supplier result before attempting `small`. The latter
is also a **full-size file**; only the old decoder is small. Get the
local configuration from a new 16-slice encoder open, not an oracle
file. Require the same checks against fresh.

This is **one differential fixture**, not independent timed arms.
It shares an original, opens it three more times for assembly, and
does extra work for refusals. A complete success entails 960 full
closed decoder pictures (four files × 120 × 2), another 309 for
rejections (three × (51 × 2 + 1)), 12 full supplier pictures and
six small ones. The output counters distinguish whole old reads,
local packet bytes, AVIO writes and final sizes. The probe leaves
private scratch files, not published links; no seek, hardware, cache
integration or reuse of verification results. Never subtract those
negative tests or the oracle from an elapsed fixture run to infer
end-to-end speed.

## Missing observation

The archived L4 take 2 (`eb0e9bf07:perf/baselines/c1-recomposition/takes/palladion-l4/w3d-take2/replay.jsonl`,
1080p, three slots, 29.083 ms/frame) is a warm **render** pass.
`pld_w3d.cpp:469–470,502–513` reads selected frames only on the
other pass. The media benchmark uses a separate handoff sequence
and defaults to NV12, not W-3d BGRA. Neither supplies S, T, G or
a decode time. No estimate from adding the two archives.

The decisive missing input is a same-build native 1080p W-3d pair
with the exact #51 change, prepared support and old/new full colour
truth, the actual patch from a matched regional execution, and a
verified 450-grid seed from the same timeline. For a file-only
comparison retain the actual seed, patch, domain, old tight hashes
and fresh edit reference; to claim end-to-end savings also need
matched independent cold + edit clocks including proof, memory and
actual overlap. Keep fresh packet parity for the fixed profile,
independent native and staged stream hashes, seek checks at 48 and
54 and full audit outside the publication clock. Do not label this
a C11 selected run: `perf/c11/lossless.py:_check_file` expects
whole-frame raw bytes per encoded and decoded position. Real
miniature work cannot be reported as either zero or a full picture.
