# When does keeping the static stream pay for its admission?

This is a **serial CPU price model** for the [direct consumer](stream.md).
It does not implement a store, upload, pin or eviction policy. Charge
one immutable Bytes range against the resident budget. Don't keep an
address in a frame key or move the charge into a transient frame.
A new program must be able to reproduce what a hit would return.
An address obtained during recording would be valid only for that
recording.

## What is in the range

Pack the static command prefix already rebound to original ordinals,
the static Hybrid64 data page and the static Mask64 data page, in that
order. The separate 64-byte metadata records command count and the two
page lengths in words, rest zero. No per-pose commands, mutable paint
table, entity, tile headers, tile lists, dynamic coverage or pointers
in the range. All of those live inputs must still be published or
bound as in the direct consumer. The host retains track state for
preparing redirects; device residency doesn't replace that cost.

[Probe](admit.h). The client interface at 78e79642d,
cpp/render/loop/include/palladion/render/loop/residency.h, keys
content hash, layout, version and usage. Size is a deterministic
**measure** on a miss, not an additional equality test. The stand-in
uses all four fields; layout version fixes the builder and compiler,
modes, standard sample pattern, encoding, byte order and interpretation.
BLAKE3-256 of a tagged little-endian input stream covers dimensions,
wide width, tolerance, and the ordered active static slots, each with
its original ordinal, rule, affine bits, counted verbs and placed-input
point bits. Inactive slots contribute no commands; moving a live draw
to a different ordinal changes the source. This is not a general
package digest. A different pattern, implementation or format must
not silently reuse the version.

On a miss, budget the actual cold bytes plus alignment. For these
bounded sizes the 78e79642d core's allocate charges round-up to 256 B
(cpp/gpu/src/core.cpp:5482, core.h:23); charges::staging adds another
such charge during a staged upload. Either path can still be refused
by the device. A handle held by a live frame precludes eviction;
retirement does not release the previous range while a pin remains.
The request gets a named refusal, not a stale hit or a retry by the
client. Uploading or Published is required for pinning (gpu.h:1070);
the accounting below describes successful publication, not readiness
before submission, completion or failure.

Only the budget arithmetic is modeled. It assumes an old conflicting
generation, if present, is already published and held, without any
pending staging bytes. There is no assumption a completed frame frees
the store's entry. Getting back to the one-generation charge requires
owner retirement **and** release of every holder and pin.

## Measurements and the decision boundary

**Keep this route behind real residency.** At the existing overlay
boundary (c16551c37 cpp/render/overlay2d/src/node.cpp, cpu and record),
the producer packs the frame's words and paints, and the pass is
given one words address and one paints address. A separately pinned
prefix is not a free capability of that binding. This study doesn't
install it. If the prefix has to be published every pose, this
construction loses on publication volume alone.

[Results](admit.tsv), generated inputs only. The original static range
has 70,707 commands × 2 words + 1,109,840 Hybrid64 data words +
1,952,288 Mask64 data words = **3,203,542 words / 12,814,168 bytes**.
All 32 opening poses including the shuffled revision rebuilt that
same range and metadata byte for byte, independently of motion and ID.
Hashing from scratch consumed 190,148 bytes per pose (6,084,736 total).
The model does not assume that computing a key implies a hit. A changed
positive colour/alpha and entity also reproduced the bytes. Translation
of just one static draw changed content with **the same byte length**.
Path replacement, changing an active static draw to transparent and
moving one into a different track all missed. Byte-count-only identity
is unsafe. The first control failed on the static transform, then the
no-hold budget model incorrectly granted against a live generation.

* Mapped charge: **12,814,336 B**; staged peak **25,628,672 B**.
  With an old, equal-size generation live, require **25,628,672 B**
  mapped or **38,443,008 B** staged. At one byte below the standalone
  boundary the mapped model refuses the range, staged refuses staging.
  With only the standalone amount available in total, the old live
  generation forces the same respective refusals. This isn't proof of
  driver allocation success, actual available budget or implementation
  of refusal handling.
* For this exact 32-pose trace with unchanged static content, subtract
  the initial static upload from the direct publication ledger. With
  R full uploads (including any repeated after loss of residency),
  publication is **4,465,150 + 3,203,542 × R** words. At R=1: 7,668,692;
  R=12: 42,907,654; R=13: 46,111,196; R=32: 106,978,494. Compare
  43,599,626 words fresh and 43,700,658 merged. Even byte volume needs
  at least 20 of the 32 submissions to avoid a static upload. This
  comparison excludes pin/lookup cost, BLAKE3, cold CPU regeneration,
  publication granularity, queues, refusals, lifetime bookkeeping,
  failures and caches competing with other jobs. A genuinely different
  static scene also changes the dynamic/selection ledger and cannot
  just be substituted in this formula.
* A native decision would need a real store, the nominated producer's
  binding and measurements of admission, upload and pin costs, with
  the current-frame materialized route as control. No device work or
  production change is part of this probe.

Columns: upload assumption, source bytes per key and over 32 poses,
prefix commands, Hybrid64 and Mask64 data words, original length and
charge, conflicting length and charge, standalone and held peaks for
that conflict, refusal reasons one byte short and with only standalone
room including a held original.

On the assigned CPU with the pinned BLAKE3 dependency in CMAKE_PREFIX_PATH:

```bash
set -e -o pipefail
d=perf/c11/pq_incremental
bash "$d/point.sh" admit
build/admit | cmp - "$d/admit.tsv"
```
