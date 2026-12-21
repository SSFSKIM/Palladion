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

## Dense history: keep the fast and compact options separate

At [40d9b11fb](archive.counts) the same two edit chains with
`-DPQ_HISTORY -DPQ_ARCHIVE -DPQ_SCRUB` passed the same checks.
**Use the pointer swaps above for a hot edit.** Compacting the
archive reduces retained storage substantially in the window, but
even a return must now reconstruct compressed slot bodies. This is
not evidence for making the archive the default.

| Retained at last C, B | Dispersed, pointer → compact | Window, pointer → compact |
|---|---:|---:|
| Two source edges | 81,446 → 52,279 | 1,523,082 → 652,874 |
| Two linear edges | 41,744 → 30,464 | 657,680 → 446,215 |
| History including cursor | 140,988 → 100,541 | 2,301,873 → 1,220,200 |
| Whole set with viewer, before optional seek | 1,983,076 → 1,942,629 | 4,271,554 → 3,189,881 |

The [source archive](../../../../perf/c11/pq_incremental/n1/beam_archive.h)
stores positions, mode and length differences, XOR of the common
extent and the unmatched bytes. Keep compressed or literal blocks.
A flip stages replacements before publishing. It never reconstructs
the decoded Site arrays. But over four flips the window required
47,763 new compressed tail allocations and the same number of frees,
read 1,302,836 B of archive and 2,226,253 B of donor bodies, and
wrote 2,226,253 B. The dispersed case made 2,350 such allocations
for a whole-set saving of just 40,447 B. The largest additional
source replay bound was 1,032,265 B window, 191,142 B dispersed,
including the target tails before exchange. Avoid adding these
again to the store peak. Build scratch alone reached 1,173,218 B
in the window. The retained advantage is not a peak guarantee.

Most raw XORs between different colours were still nearly full
width. The [linear archive](return-light-archive.h) instead stores
the displaced side of a change. On each pass, decode one side and
encode its replacement, swapping a block at a time. This allows
repetition within a side to pay even if the other side was unique.
It does not rely on byte-identical recompression. Retained sizes
can vary with direction: compare storage on returning to the same
state. Both the B and C round trips held the same book sizes as at
their preceding visits with two recorded edges.

## Direct viewer scrub, no intervening picture

[Compose](return-seek.h) the two ordered display toggles by address.
An identity toggle contributes nothing, even if that endpoint was
written twice. A changed tag with no colour change still matters.
The recipient can go C → A → C with **no edit of the underlying
scene state**. This is a temporary preview, not permission to edit
an A picture while the sender still owns C.

| Per one-way transition | Dispersed | Window |
|---|---:|---:|
| Sequential endpoint writes → direct | 2,558 → 1,131 | 46,022 → 20,622 |
| Sequential log reads → direct, B | 14,067 → 4,992 | 110,388 → 51,615 |
| Changed in B then exactly restored | 339 | 5,795 |
| Tag-only changes still delivered | 37 | 310 |
| Additional direct body and object, B | 5,304 | 51,927 |
| Builder scratch, B | 238,122 | 693,867 |
| Direct replay scratch, B | 102,629 | 117,172 |

For repeated A/C previews, not a one-off skip. Building the shortcut
itself reads both input streams once, including order predictors,
then encodes the result. The input pass is extra to the ordinary
return counters printed before composing. Even counting only input
and replay reads, the window spends 213,618 B to build and use the
shortcut twice vs 220,776 B for two sequential seeks; that small
difference ignores construction writes, compression and scratch.
The larger benefit is avoiding intermediate viewer updates. Both
previews on both grids were compared across all 129,600 endpoints
including picks. Independent snapshot differences reproduced the
net, restored and tag-only counts. No claimed latency crossover.

## Dense restore without a heap allocation per changed site

**Prefer a contiguous generation for the compact window; keep
sparse swaps for hot scattered edits.** The [fourth build flag](../../../../perf/c11/pq_incremental/n1/beam_slab.h)
`-DPQ_SLAB` changes only the current source layout and how the next
one is constructed. Keep an eight-byte key/mode and cumulative
end per site, with one arena of compressed bodies. The archived
edge supplies the exact target size. Write changed bodies directly
to the new generation, copy the gaps, and publish only after every
extent and slot has been checked. No pointers into old storage.

[Measured at f6c32bd5f](slab-return.counts), same three history
flags and both grids. The two direct viewer previews, all four
returns and all independent forward checks passed unchanged.

| Across four returns | Dispersed | Window |
|---|---:|---:|
| Target-source allocations, separate tails → contiguous | 2,350 → 8 | 47,763 → 8 |
| Unchanged payload copied, B | 1,388,398 | 114,618 |
| Target directory written, B | 518,400 | 518,400 |
| Largest source replay scratch bound, B | 191,142 → 655,083 | 1,032,265 → 962,546 |
| Whole retained set at last C, B | 1,942,629 → 1,813,261 | 3,189,881 → 3,060,513 |

The eight builds of storage are **four directories plus four
arenas**, not total allocations. Each compressed return also
created a decoder and one decompression workspace. The replay
bound includes the target while its predecessor is still live;
do not add that payload again. Record-time staging separately
includes growth of the pending body buffer. The pointer-only
history above requires **zero** replacement allocations on return
but keeps the displaced bodies. No table ranks the arms by time.

The staged and archive consumers build no expanded Delta. A
separate legacy-adapter control at `9247534fe` enabled logging on
the first storeControls revision and summed the three vectors'
capacities plus those of their nested edge vectors. The reported
delta changed from a spurious zero to the observed 2,478 B. This
does not change any of the staged trial's measured payloads.
