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

## First result: more retained bytes can cause more misses

The serial CPU guest at `faff0f3d7` via `29fb10b72`, `probe.sh
--bytecap`, passed all six files. F = initial dense or independent
proof refusal, C = clean alias, S = sparse, M = missing donor so
run dense. The fourth cut is F either way. Each pair below uses the
same positions with different **synthetic** packet sizes.

| Layout | Carry limit | Actual carry peak B | Peak incl. overlap B | Route | Full / grouped packets | Raw input B |
|---|---:|---:|---:|---|---:|---:|
| NV12 | 128 KiB | 51,210 | 1,537,578 | FCSFSSMMMM | 35 / 84 | 116,494,848 |
| NV12 | 4 MiB | 3,800,274 | 5,306,349 | FCSFMMMMMM | 47 / 42 | 150,004,224 |
| NV12 | 48 MiB | 14,994,958 | 15,159,431 | FCSFSSSSSS | 12 / 172 | 52,102,656 |
| RGBA | 256 KiB | 75,741 | 5,743,399 | FCSFSSMMMM | 35 / 84 | 310,652,928 |
| RGBA | 16 MiB | 16,749,916 | 22,411,813 | FCSFMMMMMM | 47 / 42 | 400,011,264 |
| RGBA | 192 MiB | 56,795,298 | 57,424,044 | FCSFSSSSSS | 12 / 172 | 138,940,416 |

At the smallest limit both first openings after A used the same
51,210 / 75,741 B despite two logical copies by the second. Position
12 alone exceeded the donor allowance. Its **output succeeded**, with
all remaining A′ phases readable. Bypass of new parts left A and A′
available at openings 24 and 30. No later donor fit. The middle limits
instead admitted an incomplete high-entropy prefix, evicted both
aliases and eventually abandoned that prefix too: zero retained bytes
at opening 24. That increased work from 303,372 to 390,636 cells,
against 135,684 with no misses. The largest individual buffers were
1,506,075 / 5,712,954 bytes. These are not worst-case bounds.

The negative NV12 arm vetoed publication at 12: working allowance
131,072 B, observed overlap 339,298 B including the new packet.
Already supplied 19,298,304 raw bytes. Finish failed. This is a
different condition from an oversize optional donor. Every successful
NV12 / RGBA arm wrote 27,319,251 / 103,632,052 B and read the entire
27,318,710 / 103,631,527 B result. Independent dense checks read
27,318,506 / 103,631,222 B. Process peak including controls 418,816 KiB.

## Can a complete replacement earn the eviction?

At `ff73efa35` (`probe.sh --defer`, same serial guest class), compare
the earlier speculative rule with a deferred arm. In both, never
retain the last cut for future use. This uses the known film length,
not a future hint. Deferred retention uses only spare capacity after
natural expiry through the first five writes. On the sixth, and only
if the prefix survived, replace older sets as needed now that the
exact cost is known. There is still an additional in-flight packet.

All ten candidates passed against fresh dense controls. On the
59-position sequence, at 4 MiB NV12 and 16 MiB RGBA:

| Layout / rule | Carry peak B | Incl. overlap B | Abandoned prefix B | Raw input B |
|---|---:|---:|---:|---:|
| NV12 speculative | 3,800,274 | 5,306,349 | 5,903,627 | 150,004,224 |
| NV12 deferred | 4,182,548 | 4,908,540 | 4,382,532 | 68,442,624 |
| RGBA speculative | 16,749,916 | 22,411,813 | 33,357,920 | 400,011,264 |
| RGBA deferred | 16,476,673 | 18,290,007 | 17,978,059 | 182,513,664 |

Abandoned prefix bytes sum the **previously retained** new backing
discarded on a failed admission, once per such prefix. Exclude the
current write and shared clean aliases. This isn't bytes transferred
or a peak. Deferred admission preserved the 1,755,777 / 6,728,511
bytes of prior history at opening 24. Both layouts went from
FCSFMMMMMM to FCSFSSSMSS: six capacity misses down to one, 390,636
to 178,236 input cells and 47 to 18 full packets. Group submissions
**rose** from 42 to 148. Same output write, closed read and fresh
reference byte counts as above.

### One-byte converse

Another 17 positions: two independent full cuts A and B with identical
pictures but distinct backing, then C, a five-position update of 25
histories from B only. No alternate source search. The first five B
packets must all be available even if one permits retaining just the
prefix needed by the short tail. Choose a pressure point T from the
fresh control for this test: all of A plus B's first five backing
sizes. The runtime policy sees just the configured cap.

| Layout | T in bytes | Speculative at T−1 | Deferred at T−1 | Deferred at T |
|---|---:|---|---|---|
| NV12 | 11,782,541 | FFS | FFM | FFS |
| RGBA | 51,432,432 | FFS | FFM | FFS |

At T−1 the speculative arm evicted A and retained B. The deferred arm
protected A and abandoned B at its fifth packet, discarding 4,271,276 /
18,426,453 prefix bytes. Both saw exactly T bytes of overlap. At T the
deferred arm carried the fifth packet and could replace A on the sixth;
peak overlap reached 12,888,952 / 56,349,892 bytes. There is no fourth
measured arm. FFS charges 101,700 input cells (12 full and 20 group
packets); FFM 137,700 (17 full, no groups). All wrote 18,388,480 /
79,995,159 B and checked 18,387,939 / 79,994,634 B. Fresh references
checked 18,387,767 / 79,994,471 B. Whole process peak 389,876 KiB.

**Decision:** retire proven-unselectable generations first. When new
sizes are uncertain, deferred replacement is a useful control, not a
universal rule. A known miss costs a dense cut, not the loss of a file.
For an actual choice between policies, retain per-position backing
sizes, alias identity, pressure decisions, shape recovery and elapsed
time on the intended producer. Don't derive them from final file size.
