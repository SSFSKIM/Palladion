# A byte ceiling for compressed donors

The [opening schedule](2026-12-17-ffv1-retention.md) can answer
questions about the number of retained parts, but **not their bytes**.
The four producer crossings in
`8ef988915:cpp/media/tests/sparse/CHOOSE.md` recorded peaks and totals,
not individual packet sizes. A peak does not identify the subset that
would fit at the preceding opening. Use a separate synthetic pressure
test rather than fitting a per-cut distribution to those numbers.

## What is bounded

`faff0f3d7:cpp/media/tests/delivery/bytecap.{c,py}` wraps the private
direct lag transport without changing previous entrypoints.

* **Donor allowance B.** After every completed position, sum
  `AVBufferRef.size` for distinct packet backing objects in the ring.
  Compare identities, not timestamps, estimated bytes per pixel,
  logical payloads or the number of live descriptors. Nothing larger
  than B may carry into the next position. A clean copy can have a
  different PTS yet share all its compressed bytes.
* **One in-flight result.** Before pruning, a direct sparse join
  can overlap the entire previously retained set. Check the high
  water of distinct backing plus this overlap against an independent
  working limit. Give the normal arms B plus 16 MiB. Check also that
  the actual peak never exceeds B plus the largest single packet
  backing. A negative arm gives the writer no additional allowance.
  On overrun invalidate the candidate and require finish to fail.
  The allocation and private write have already occurred. This is
  a strict publication veto, **not** prevention of transient allocation.
* Neither limit includes codec state, sparse group outputs, producer
  books, readback, queue or mux storage, allocator slack, reference
  work or verification. A cap on process memory would need a separate
  reservation and allocation policy covering those. The [bank's own
  state limit](2026-12-17-ffv1-bank.md) is orthogonal.

## Which part survives?

Keep the proposal from the opening hints, including when a prior part
wasn't retained. Before consulting the proposed mask, require the
correct absolute generation at the same phase for *every* needed
position. The effective source is neither a guessed replacement
nor the nominally nearest surviving packet. On a known miss make a
full cut from position zero of that cut, back=0, and seed complete
support before considering a later hit. In a real producer an evicted
book also rules out a hit. A packet hit cannot waive the colour proof.

The current part's sizes become known one packet at a time. After the
mux accepts each position, test the union of the new prefix and unread
donor suffix. If even that union exceeds B, give up **retention** for
the entire new part, not its output. Release its already written
prefix, discard each subsequent descriptor after use, finish consuming
the selected donor. Otherwise try to keep the new prefix and evict
older optional histories oldest first until the live set fits. If a
victim is the current source, release only phases already consumed and
keep dropping them as they are consumed. That source is no longer a
future option. On slot wrap, use absolute generations, not just the
slot number. There is no prediction of how much a later phase will
cost or which mask a later opening will choose. This policy does not
claim optimality.

## Control

59 positions: 6 positions per part except the last five. In order:
a small full A, a clean alias A′ of A, 46 synthetic changes against A′,
a dense high-entropy cut, then six updates of widths 22, 24, 26, 28,
28 and 5, always **proposed** four parts back. Thus one large result
can exceed B even while the rest of A′ is still needed. A
later capacity miss uses the original full picture, not the partial
strip. No immediate raw hold discount: every required position pays
its full or selected input charge. These synthetic masks isolate
transport behavior; the producer's hint calculation and proof work
are not part of the test.

The independent dense picture generator traces each site's last
change along the prescribed picture dependencies, with no cache or
availability inputs. Check the active backing length against its
fresh packet size plus the observed 64 padding bytes. Reconstruct
the distinct and logical byte totals at **every** step independently
using logical alias roots and the retained generation bits. Verify
that every remaining donor phase is still present and that no absent
generation resurrects. Require continuous and reset tight checks,
profile and ordered packet SHA-256 against the dense control and the
[explicit clock](2026-12-17-ffv1-rates.md) check before linking.
