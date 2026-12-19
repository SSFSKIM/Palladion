# A conversion can age out before the encoder releases it

**Keep depth 16. On long holds, test re-reading the next returning
NVENC slot while it stays externally owned.** No new surfaces, no
overlapping maps, no change to cadence, prediction, queue depth or
collection order. Not a generic last-frame cache. This requires a
native check that a registered input stays intact across read, unmap
and remap in the same session. No such proof, implementation or
timing here. Source at `60a36a37b`; historical one-step C11 labels.

## Why this is not an adjacent hit

`cpp/media/src/nvenc_sink.cpp:41–55,91–121,255–298` selects slot
i mod D and collects its previous encode before overwriting it.
Index by **session ordinal** i, not source frame number. Even a
non-contiguous CLI frame list fills the ring consecutively. Keep the
association between registered input, bitstream buffer and slot.
An initial X followed by 16 copies of A still has X in slot 0 at i=16:
a shortcut based on the adjacent hold would encode X. At i=17 a
further A can instead use slot 1, *after* receiving i=1. Never
receive the newest slot first to chase an adjacent hit: that changes
the bitstream order, or needs new buffering, and serializes the queue.

With fixed conversion and no time-dependent dither, an uninterrupted
run of L equal complete render keys needs at most min(L,D) conversions
if the external read is repeatable. Thus the conservative opportunity
is sum max(0,L−D). A run count saturating at D+1 suffices. No need
for a general history to cover non-adjacent returns: benchmark-audit
(channel c9038ca5:43) reports just 10 of 5,540 slot matches across a
change per version in the 16 development 2D pairs at D=16. This means
5,530 of 6,919 adjacent holds are reachable without those ten and
without a second surface pool, conditional on the device proof.

Independent arithmetic on `perf/c11/part-keys.json.gz`, Noto recap
edit. Of 663 adjacent holds, ten runs at least 16 positions long
(labels 49,98,153,183,232,317,876,931,961,1061) lose 15 hits each
to warming the ring. Short multi-position runs (0,287,347,449,797,827)
lose 8+6+10+8+2+5. So **474** eligible, not 663. Same lengths on
original. The one further non-adjacent match (1007→1023, label 974
on edit) is not taken. Physics has seven two-picture runs and no
16-back return: **zero**. Its 62 non-adjacent returns 24 apart do
not justify growing every queue. At 1080p, 2048-byte pitch, 16 inputs
already request 53,084,160 bytes of exported NV12; eight more cost
26,542,080 before allocation rounding and bitstream buffers.

## An interaction that changes the comparison

In [the actual recap frame lists](2026-12-20-recap-template.md),
[0,660) has 219 adjacent holds. Its six long runs and short runs
0,287,347 leave 219−90−8−6−10 = 105 slot hits. Frame 660 starts a
different key; a fresh ring there loses none of the remaining 369.
Packing removes 180 positions **inside** the 325-position final run,
leaving 145, still much longer than 16. All 180 would have been slot
hits. Counts below assume a fresh session for each listed input
stream, not each two-second group.

| Pair route | NVENC inputs | Conservative slot hits | Conversions left | Ideal adjacent conversions |
|---|---:|---:|---:|---:|
| Cold + cold | 1,439 + 1,439 | 474 + 474 | 965 + 965 | 776 + 776 |
| Prefix-only | 1,439 + 779 | 474 + 369 | 965 + 410 | 776 + 335 |
| Prefix and templates | 1,259 + 599 | 294 + 189 | 965 + 410 | 776 + 335 |

**Zero extra conversions saved by templates even with this weaker
rule.** They still remove 360 hardware submissions, maps, output
collections and associated waits if the closed-file test passes.
Prefix-only plus this slot rule avoids 843 conversions vs prefix-only
alone: 2,622,067,200 active NV12 bytes of writes plus source reads,
not measured DRAM traffic. The encoder still reads each position.

## The ownership condition that decides it

* The caller has the render key (`cpp/daemon/jobs/src/jobs.cpp:858–906`);
  `FrameSink::record` receives only a texture and command encoder
  (`cpp/media/include/palladion/media/sink.h:56–69`). Texture pointer
  equality proves nothing. A session-scoped indication of consecutive
  exact keys, invalidated by any profile, surface or session change,
  is a prerequisite. No lookahead or extra key pass required.
* Only after the ordinary oldest-slot receive succeeds, including
  bitstream unlock, producer outcome check, mux acceptance and NVENC
  input unmap, can another use be considered. Keep that buffer on
  the **consumer** side. Remap the registered input for a new encode,
  with the **new** local timestamp and output collection. Don't put
  a Vulkan read, acquire or release of that buffer in between.
  `cpp/rhi/src/vulkan/device_vk.cpp:3086–3144` models the external
  user conservatively as a writer; successful take-back doesn't
  certify pixels. If the native API/driver does not preserve a
  read-only input across this cycle, drop the optimization.
* Separate **ownership serial** from **current submission result**.
  `submitted` currently unconditionally replaces `handedOff`
  (nvenc_sink.cpp:62–68). That would be fictitious on a hit. Retain
  the actual handoff serial until mismatch or final take-back.
  For the first experiment keep one ordered main-queue submission per
  occurrence even on hits, CUDA timeline wait and per-occurrence
  `encodedFrom` failure gate (303–369). The original write has already
  passed `wait` at first receive. A later successful remap cannot
  rescue a failed submission; `settle` only establishes completion
  (`cpp/rhi/include/palladion/rhi/rhi.h:855–866`). Latch failure,
  drain and release; never publish a partial stream. On a miss return
  to ordinary take-back/convert/handoff; at teardown close the external
  user first, then take back every still-external buffer, even on error.
* Metal's pool return proves release, not preserved contents. Its
  arbitrary assignment and eviction (`vt_sink.mm:140–203,393ff`)
  are not a modulo ring. Give this rule no VT credit.

Smallest decisive native control: at depth 16, X A×33 B×17 on a
single session (51 outputs). A hits at 17…33 including a second remap
of slot 1; B misses at 34 and first hits at 50. **33 conversions, 51
encodes**, distinct X/A/B with all three planes nontrivial. Compare
every closed-file decoded plane with unmodified conversion on the
same renderer/encoder; separately compare active pitched inputs after
release in a validation-only run. Include producer failure on a hit,
an early overwrite control, short drain and normal teardown. One
wrong sample, missed failure, ownership error or extra wait that
erases the file-close gain rejects this as a transparent optimization.
No extrapolation from this short control to recap throughput.
