# Returning to an earlier editing state

**Keep the four return trips out of the renderer.** For each of
the two [display-ready fixtures](OPAQUE.md) the CPU trial rendered
lifts 35 → 105 → 70 (A, B, C), then went back to B, back to A,
forward to B and forward to C without a new solve. Return work is
not free. Two stored edges are inexpensive on the dispersed sample,
but on the window they approach the capacity of separate versions.

## What changes hands

One [in-process cursor](return.h), two adjacent recorded edits.
Bind a move to both the current state and its publication number:
coming back to the original content must not revive a stale command.
No cross-session reuse. Reject stale, duplicate, missing or skipped
moves before applying them. A bad packet suffix cannot commit a
source change. A failure after source commit aborts the invocation;
there is no cross-layer transactional recovery claim.

* [Source](../../../../perf/c11/pq_incremental/n1/beam_store.h):
  exchange modes, lengths and compressed tail ownership with the
  staged slots. Keep the exact previous end, not a depth counter.
  A flip reads no packet or compressed body and allocates no tails.
* [Order](return-order.h): record every touched endpoint in the
  actual write order, not a sorted damage mask. For each frame
  this can be two increasing passes: covered first, then mixed.
* [Linear colour](return-light.h) and [pick](return-pick.h):
  retain reversible bit differences, never palette indices. Read
  the preimage without encoding it. Keep signed zeros and both
  materials; the namespace bit is independent of the numeric ID.
* [Recipient](return-view.h): apply the same display toggle on
  initial edit delivery, undo and redo. Its only inputs are the
  address stream, its own previous RGB8 pair and tag, and the
  display log. Shared channels and equal materials can compress
  well, but a tag-only change must survive. There is no network
  framing or implied wire compatibility.

## Measured storage and work

[Receipt](return.counts), `b82cddf96`. Bytes are retained capacities,
not RSS or file sizes. The first five rows sum both edges while at C.
Compressed source tails exchange sides, so compare the store and
both history edges together, not an isolated allocation on one side.

| Bytes | Dispersed | Window |
|---|---:|---:|
| Source edges | 81,446 | 1,523,082 |
| Address order | 1,784 | 4,196 |
| Linear colour | 41,744 | 657,680 |
| Tagged picks | 3,994 | 9,875 |
| Display edges | 12,004 | 107,024 |
| Book including cursor | 140,988 | 2,301,873 |
| Store + source edges, invariant after C | 717,990 | 2,351,491 |
| Whole retained set at first C | 1,983,076 | 4,247,650 |
| Whole retained set at last C | 1,983,076 | 4,271,554 |
| Three separate source and picture capacities + one viewer, modeled | 4,487,277 | 4,821,112 |

The whole set includes one 518,432 B viewer. Comparison model:
sum the three observed forward resident source and picture sizes,
add one such viewer, no sharing. It is not another measured
implementation. Returning to A grew the window picture palette by
23,904 B. Store plus book did not grow. A linear reader uses a
34,304 B dictionary; the separate display decoder reached 141,040 B
including output scratch. Build-side staging, rendering and audit
copies are not in the retained figure.

| Across undo × 2 and redo × 2 | Dispersed | Window |
|---|---:|---:|
| Compressed site slots exchanged | 2,782 | 50,808 |
| Exact picture updates and recipient updates, each | 5,116 | 92,044 |
| Linear stream bytes read | 79,560 | 1,296,372 |
| Pick stream bytes + reference rereads | 11,534 | 25,212 |
| Source decodes, light solves, RGB transfers for playback | 0 | 0 |

The address stream is traversed twice per return, once by each
consumer. Recording an edit reads both the old and new display
values at the producer. Those are **not** two deliveries: the
seven publications wrote 40,074 / 170,466 recipient endpoints
respectively, including cold. A return can invalidate a palette
entry; a later demand for a new RGB transfer still pays for it.

## Verification

Same [two chains, compiler and attribution](SCATTER.md#reproduction-and-limits),
with `-DPQ_HISTORY` and the locked Zstd headers and static library
from the release build's zstd_DIR. Preserve the Japanese Classroom
conversion by NovaZeeke via Benedikt Bitterli (CC BY 3.0) and AgX
notice. All ten packet hashes match opaque.counts.

After every return, check the whole source, picture (including
continuous encoded values), both displayed colours and tags against
the frozen state of the corresponding forward publication. Only
after completing both round trips, verify the forward states against
fresh independent files. The renderer, history and viewer never read
the snapshots. Across both grids this checked 453,600 endpoints and
3,628,800 pose records; these are seven states per grid, not seven
fresh renders. The audit itself made 226,814 / 226,800 RGB transfers,
reported separately. No elapsed-time or device claim.
