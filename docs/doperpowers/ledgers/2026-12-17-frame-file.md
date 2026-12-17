# One finished RGBA frame, a PNG and the frame cache

**Use one tight source for both. Release the cache writer's reference
after the last input read, before its first blocking file operation.**
If the producer lends a much larger physical chunk and a second
full-frame reader or a long queue would keep it, examine one shared
tight copy instead. Don't issue another download. A separate decision
is whether to stream PNG bytes: that's attractive even with the
existing CPU vector. Two streaming encoders alone cannot release a
mapping while one is stalled reading it.

Private synthetic CPU evidence, [driver](../../../cpp/media/tests/delivery/frame_file.cpp)
and [implementation](../../../cpp/media/tests/delivery/frame_file.inc).
No GPU, scheduler, daemon, threads, hardware parity, timings, production
cache entries or change to the loop. This is full-resolution RGBA,
not the reduced RGB sheet. Compare bytes at the file boundary, not a
different colour path or a display test.

## What is already shared

* [Frame job](../../../cpp/daemon/jobs/src/jobs.cpp#L1016), blob
  `f42a5bbfc`: on success get pixels, make the **whole PNG** inside
  the callback, finish render_frames, check backend errors and report
  nonfatal store failures, then write the PNG. A frame-cache hit
  has a CPU vector and skips rendering and store. With a miss,
  [delegate](../../../cpp/render/delegate/src/delegate.cpp#L314)
  fetches once: even when an accepting writer asks after the callback,
  it shares the CPU pixels. Legacy [read](../../../cpp/render/frame/src/frame.cpp#L841)
  already copies padded readback into tight CPU RGBA. No 2× readback
  saving here.
* [Writer](../../../cpp/render/delegate/src/frame_cache.cpp#L327)
  retains its shared pointer until stage returns, including disk I/O.
  Its one-shot [compressor](../../../cpp/render/delegate/src/frame_cache.cpp#L96)
  has finished reading the source once compression **and** BLAKE3
  return. The returned compressed span belongs to thread-local scratch
  until that thread's next encode. Early release requires the last
  source reference to go away, not just the writer's: in particular
  legacy `last.cpu` can remain live through the final writer drain.
  The models explicitly drop the PNG owner's reference after staging;
  they do **not** measure today's daemon freeing that memory.
* For comparison, C12 at `fff70c1e1:cpp/graph/src/today.cpp:144` roots
  the same RGBA node for a frame and a store. Model a single final,
  eligible, tight output. A readback hold charges its **whole physical
  chunk**, not just those pixels, until the last owner releases
  (`cpp/gpu/include/palladion/gpu/gpu.h:1226`). No claim that the
  interim sink can release a position early or that an actual graph
  successfully acquired such a hold. If the sink must keep it through
  commit I/O, count it as another owner. No hook work or early right
  to publish is assumed.

## Cold producer: retaining the right bytes

[Serial runner](../../../cpp/media/tests/delivery/probe.sh) `--frame-file`,
pin `97f161f95`, [counters](2026-12-17-frame-file.txt). One translation
unit extracts the unmodified stock cache codec methods and BLAKE3
functions without the schema or worker pool. Stock PNG blob `4517c1394`,
cache blob `3625628af`, zstd 1.6.0 level 3 and BLAKE3 1.8.9. No timing
results used. Six inputs include variable alpha controls, exact
65,535 filtered bytes, 131,072 raw bytes, odd sizes, flat bands and
noisy opaque pixels. One synthetic key per isolated trial, not a test
of key derivation. All 60 successful paths matched **every byte**
of the stock PNG and decoded through stock cache verification with
the full digest enabled. Compressed cache byte identity is a separate
test below.

Let R be tight bytes. The chunk C in this stress case rounds R up to
2 MiB and adds one 2 MiB sibling granule. These are actual allocations
in the model, **not** a device allocation rule. At 1920×1080,
R = 8,294,400 B, C = 10,485,760 B, output F = 8,296,178 B. Raw RGBA
plus stock PNG encoder's three main live payloads sum to at least
33,182,179 B before allocator slack, distinct from a legacy staging
buffer or writer scratch. The trial instead writes sequentially to a
private PNG with a 65,540 B block buffer, zero row filters and the
original single IDAT. Publication still waits for its own check.

For an **isolated** tightly packed frame the actual C12 class rule
at `fff70c1e1:cpp/gpu/src/core.h:24–54` instead aligns to 256 B and
above 1 MiB rounds up in eighths of the highest power of two ≤ size.
That projects to 8,388,608 B at 1080p and 33,554,432 B at 4K:
only 94,208 and 376,832 B more than a tight copy respectively.
Copying just to recover that padding is a poor starting point.
Detachment trades *which budget* carries the frame during a delay
and can free an entire shared or oversized chunk. Count the actual
placement, including any hold top-up (`gpu.h:1308–1321`), before
attributing the larger stress charges below to a real job.

Retained **source** bytes, evaluated at the first cache body write
and after staging just before a delayed additional CPU consumer. The
latter checks a contiguous full RGBA image, not just a prefix; the
source is charged until its last use. Delays are event order, not sleep.
No column includes the compressor or private files.

| path | at disk, no extra reader | at disk, extra reader | before late reader | additional work |
|---|---:|---:|---:|---|
| shared | C | C | C | share until cache close |
| detached | R | R | R | copy R once; C and R overlap during copy |
| early | 0 | C | C | drop writer reference after one-shot hash + compression |
| tee | C | C | C | feed 64 KiB spans to both during PNG staging |
| replay | 0 | 0 | 0 | reread the full private PNG once for cache; again + materialize R for late reader |

* Shared, detached and early use a one-shot output bound of 8,326,928 B
  including the 128 B header, plus 1,303,592 B reported zstd context
  at 1080p. All three reproduced the full stock cache bytes. Early
  still carries C while queued and while compressing. It removes C
  from a disk stall **only** when the PNG and all other readers are
  done. For q distinct, independently held delayed chunks the charge
  is their sum, never the number of references times C. For example,
  four such 1080p chunks would hold 40 MiB, not a measured queue.
* Tee and replay instead use a 65,536 B output buffer plus a
  3,663,401 B sampled zstd context. Single pledged-size frame, no
  intermediate flush, checksum and content size, body at offset 128
  then fill the header. A slow tee cache write can hold up the PNG
  **and** its input. Replay decouples that delay but rereads F and
  checks BLAKE3 over the complete PNG against its in-process seal
  before publishing. With a late reader, 16,592,356 B reread, and R
  allocated just after the reported tail checkpoint. Don't prefer
  replay by default. PNG staging itself can block all models.
* At 1080p the banded entry was 22,155 B in every arm. The noisy
  opaque frame disproved a blanket cache-identity claim: one-shot
  7,086,768 B, tee/replay 7,089,185 B (four differing trials including
  late-reader variants). The exact input, BLAKE3 and decoded cache
  pixels still match. Do not substitute a streaming compressor when
  compressed bytes are required to remain identical.

### Can stable input keep stock compression with bounded output?

[Second run](2026-12-17-frame-stable.txt), pin `a987aedab`
`--stable-file`: give the statically linked zstd codec the whole
unchanging input with `ZSTD_c_stableInBuffer` and `ZSTD_e_end`,
drain into 65,536 B buffers. Retain until zstd acknowledges the end;
if interrupted, destroy the context before releasing its source.
28 more successful cases with stock-exact PNG and decoded cache,
including 4K, ten more refusal/publication cases. These counts are
trials, not distinct scenes.

| opaque noise | stock / early cache B | tee B | stable B | chunk held at first write, stable |
|---|---:|---:|---:|---:|
| 1920×1080 | 7,086,768 | 7,089,185 | 7,089,175 | 10,485,760 |
| 3840×2160 | 28,347,369 | 28,356,781 | 28,356,787 | 35,651,584 |

Stable reduced the sampled context from 3,663,401 B to 1,435,177 B
but **still didn't reproduce stock compression**. On the banded
1080p frame, the 22,155 B entry fit the first output and zstd had
finished before the write. The hold then fell to zero unless a
second reader still needed it. Early one-shot used 33,307,328 B of
bound with header at 4K, regardless of compressibility. Keep the
one-shot path for identical entries; count memory per active writer,
including high-water scratch retained when idle, not per frame ever
submitted.

## Hits and delayed failure

* On a [hit](../../../cpp/render/delegate/src/frame_cache.cpp#L177)
  there is **no GPU chunk**. A consumer needing a full frame should
  normally share the already decoded tight vector. For PNG alone,
  the control streams one bounded file into the private PNG. Check
  the regular file size, 128-byte header including key, dimensions,
  magic, layout, codec, both lengths, reserved bytes and header check,
  zstd frame magic, advertised size and checksum flag; require one
  complete frame with no trailing bytes, exact decoded count, checksum
  success and matching BLAKE3. Limit the decoder window to 16 MiB for
  this test, not an equivalence claim on every stock-accepted file.
  Both reference and candidate use strict digest verification; stock's
  optional raw check is off by default.
* All seven valid load trials produced the stock PNG, including the
  4K cache read of 28,347,369 B → 33,177,600 decoded B → 33,182,358 PNG B.
  At that point the sampled decoder context cost 2,586,416 B plus
  65,536 B input, 65,536 B output and 65,540 B PNG block, not a full
  cached file and frame. This is not RSS. Stock load itself can have
  compressed and decoded vectors live together, then drops the former.
* The five negative hits were a truncated header, wrong key, trailing
  byte with repaired header, final checksum corruption, and a raw
  digest mismatch with repaired header. All missed without modifying
  either final file. Bad checksum still wrote 8,258,083 private PNG B;
  wrong digest wrote 8,296,158 before rejection. Charge that abandoned
  work **plus** any subsequent fresh render. The probe stops at miss;
  no render fallback measured. Production must distinguish a bad
  cache (miss) from a PNG I/O error (job failure); the isolated hit
  test injects only invalid inputs, not write errors.
* The cold controls stage PNG and cache in separate exclusive files,
  check close and rename independently. A cache write stopped partway
  (fault 1) warns, discards the cache candidate and still allows PNG;
  forced PNG rename refusal (2) or stopping after cache publication
  (4) preserves that published cache but leaves the old PNG. A failed
  common gate before publication (3) or an interrupted attempt (5)
  leaves neither new file. A corrupted private PNG in replay (6)
  failed the wire seal and discarded both. All 36 cold fault trials
  checked both final names and temporary cleanup. They model ordered
  decisions in a single directory, not crash durability, races or
  a promise of atomic publication of the pair.
* The old job keeps the cache's own guard and backend check before
  the PNG write. In N4 terms the cache's publication gate doesn't
  commit the consumer; still require the current attempt, final clean
  dependencies and a separate open commit gate. A privately staged
  file is not an accepted output. No retry may use a superseded hold.

The receipts report `held_disk` and `held_tail` as chunk + detached CPU
bytes. `extra_raw` is late replay materialization. `raw_hashed` counts
candidate cache-input BLAKE3 plus replay wire seals, not header checks,
PNG CRC/Adler, zstd checksums, the independent late-reader digest or
audits. The oracle, synthetic inputs, full-file comparisons, negative
fixtures and stock decodes are outside the candidate accounting and
run in the same process. No borrowing, replay or early release has
been enabled in the engine.
