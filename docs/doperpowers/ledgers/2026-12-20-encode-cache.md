# Why a cache-only revision can still fill the encoder

**Measure where the encoder runs out of work before changing the cache.**
The 1080p Metal cue-only revision removes all 104 renders. It still
expands and uploads 862,617,600 bytes, converts 331 pictures, and
submits all 331 timestamps. A reported zero readbacks or host barriers
does not measure any of those costs. This is an analysis of C3's existing
paired evidence and the implementation at `69178c77a`, not a new timing.

## Paired evidence

Warm hardware encode, one revised package (all eight copies SHA-256
`8f78e331d0d78e39e14b6ceacca883dd099e8a57774fe34e1cf032a8297658f3`).
The existing ring-pairs reports for C3 #575 record these job seconds;
N = no cache, C = read cache. Exclude the preliminary 0N. All eight
report 331 frames, 227 reused and 937,911 bitstream bytes; N rendered
104, C hit 104. Byte count does not establish visual parity.

| Order | N | C | C − N (ms) |
|---|---:|---:|---:|
| NC | .668444 | .670832 | 2.388 |
| CN | .649023 | .657728 | 8.705 |
| NC | .638248 | .643896 | 5.648 |
| CN | .638066 | .653519 | 15.453 |

The ratio of arm medians is +1.86%; median of paired differences
+7.1765 ms (median of ratios +1.11%). This small sample without
stage attribution does not identify a regression mechanism. The
first uncontrolled observation is not a usable estimate.

## What the counters omit

- The retained cache has 104 entries totalling **4,413,155 B**
  including headers (min/median/max 23,139/39,192/62,023). Inspection
  of sizes and header fields only: all 104 keys matched their filenames,
  declared lengths matched extents, dimensions 1920×1080, raw size
  8,294,400. No payload or timing measurement. The
  [load path](../../../cpp/render/delegate/src/frame_cache.cpp#L136)
  reads a bounded file, checks the header and Zstd frame, allocates
  a raw vector and verifies the content checksum while decoding. An
  optional extra full raw digest is off by default. That 195× expansion
  makes the directory size a poor proxy for a hit's work.
- [Dispatch](../../../cpp/render/delegate/src/delegate.cpp#L393)
  snapshots and keys every request before testing consecutive reuse.
  In this all-hit case a load and delivery complete inline before the
  next lookup. The four-entry pending limit is **not** a prefetch queue:
  hits can accumulate only behind outstanding render tickets.
- [Encode](../../../cpp/daemon/jobs/src/jobs.cpp#L841) retains a single
  upload texture across a hold. The 104 distinct pictures each incur
  [a mapped staging copy](../../../cpp/rhi/src/metal/device_mtl.mm#L1771)
  and an upload before conversion. This is logical volume, not a DRAM
  counter. [Host barriers](../../../cpp/rhi/include/palladion/rhi/rhi.h#L712)
  count GPU visibility to mapped reads, not CPU waits or uploads.
- Both arms [convert again](../../../cpp/media/src/vt_sink.mm#L191)
  for each held timestamp. The 227 holds alone correspond to 706,060,800
  logical NV12 bytes, excluding padding. At default depth 16 the
  [producer can wait or force completion](../../../cpp/media/src/vt_sink.mm#L149).
  [VideoToolbox delivery](../../../cpp/media/src/vt_sink.mm#L450) and
  [mux handoff](../../../cpp/media/src/vt_sink.mm#L495) are distinct;
  output credit is returned only after the latter.

## The comparison that would change the decision

Capture one fixed-size CPU record per timestamp with no new GPU wait:
key-ready, cache read and decode boundaries, upload return, conversion
submission, GPU callback, encoder call boundaries and mux enqueue.
Record depth waits, forced completions, outstanding counts, final
drain and close separately. Align by output position and use wall
intervals; adding overlapping durations double counts.

If the pipeline empties during hit supply, compare one lookahead
decode against serial supply, charging the extra 8,294,400 B raw slot,
bounds, cancellation and fallback. Keep validation before publishing
a hit. If output cadence is unchanged and the saved work turns into
depth waits, reduce repeated *conversion* under consumer ownership
instead. Holding a source texture does not permit writing an encoder
surface that is still in use. Skipping timestamps or altering the
codec is not an equivalent control. No scheduling or default change
is justified by these totals alone.

## What this exercises in the port

Do not use the current hit count as the target for the new loop.
The N4 [cache policy](../plans/2026-12-14-p1-c12-n4-frame-loop.md#L278)
explicitly excludes 2D-only frames from automatic reads and writes.
For a 2D-only revision like this one, compare forced reads against
no reads to isolate the transport cost, and verify automatic mode
does not depend on populating the disk cache. Keep adjacent holds
distinct from disk hits. For a mixed scene eligible for automatic
reads, measure both paths against the same output and reuse schedule.
A conversion or codec bottleneck common to both can put the same
floor under both paths even if drawing and loading have different
costs. The observed job difference is not a per-frame load price.
