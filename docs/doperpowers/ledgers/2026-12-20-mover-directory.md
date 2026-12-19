# Can a moving transparency list dispense with dense seeding?

**Yes for the copy; not necessarily for traffic.** Reject restoring the
static directory in place. Keep a read-only base and a smaller writable
directory for moving links. This is a candidate for memory pressure,
not a throughput recommendation. Against the [fitted shared capture](2026-12-20-transparent-reopen.md)
it has a narrow chance to erase the preview reservation penalty.
More than 263 active 8×8 tiles or two concurrent large tail groups
lose that target under the substitution below.

Private source analysis at 60a36a37b and b891c133a, not a run of the
proposed layout. Nothing about shading, tie resolution, the exposed
view or motion sampling changes.

## Why not undo the prepends?

At b891c133a `cpp/render/view3d/src/view.cpp:386–396,492–521` copies
the retained head/count plane pair into per-view storage. A mover
participates in the ordinary head exchange there. It cannot instead
edit the input in place and promise to restore it when finished:

* The same base must be usable by other consumers, including reruns.
  A view-local queue or node failure can skip precisely the tail that
  would undo its writes. The requested-count path can suppress **all**
  tail sorts on a node miss.
* The 4096 bucket writes 20,480 u32 per simultaneous group over the
  dead local planes (`shaders/view3d/tail.slang:7–31`). A head restored
  during shallow would be destroyed even on success. A bound based on
  this clip rarely exercising that bucket is not a lifetime proof.

## An alternative with exactly one static chain per pixel

Let P be pixels, A=64 × number of allocated mover tiles. The tile set
must cover every possible **moving transparent** build write at all
poses. It needn't predict visible stationary layers or even contain a
moving opaque draw. The calculations below overinclude the sphere.
An unproved set uses the dense path. On any unexpected attempted
write outside the map, signal failure before indexing, discard the
attempt and regenerate dense.

1. Retain the immutable 8P-byte static head/count as before. A private
   setup kernel in place of its fill initializes the heads to zero
   and the count words with a 1-based tile rank in the low 19 bits
   (0=inactive, at most 524,287 active tiles). One u32 per screen
   tile in Stream, uploaded **once**. The high 13 bits count granted
   static links, saturating at 4097. An unsigned atomic add of 2¹⁹
   preserves the rank, even on wrap. If the prior count was ≥4096,
   exchange the word with the same rank and count 4097. No readers
   until the pass ends. After any overflow the final count must be
   4097: a wrapping add itself owes an exchange, and any add after
   the last exchange would also owe one. The transient value cannot
   be used for allocation. The ordinary guarded node pool, **not**
   this field, grants records and reports demand.
2. Clear local mutable heads and counts for A pixels. At moving
   build, map the pixel to (rank−1)×64 + local index. Count dynamic
   requests as before. Exchange the local head only upon grant. The
   unique exchange returning zero links its new record to the
   tagged immutable head; later ones link to the old local head.
   This works in any exchange order because walking starts only
   after build completes. Never mutate a static next pointer.
3. Shallow starts with the local head when nonzero else the static
   head. Classify on static granted + dynamic requested (or granted
   in that control), saturating at 4097. On success this is precisely
   the old length. Tail tickets retain **full-frame pixel** and
   merged head; tails need no tile lookup. Static masks are still
   tested against current opaque depth on both routes. Short static
   capture supplies only real links and is retried independently;
   dynamic shortfall still suppresses sorts in requested mode.
   A rejected trial cannot supply picks, colours or a prefix.

The private raster push is 104 B, leaving room for the static directory
address. Resolve already uses 128 B. One way to keep it there is to
put opening entity words in the paired Step + Draws upload, using a
checked offset and presence field in private uniforms; repurpose the
entity address for the static directory. Budget all reads and declare
the extra dependencies. Use a separate capture-private layout and keep
the original shader entry for the matching control. Don't reassign
the strided dispatch limit. See `cpp/render/view3d/include/palladion/render/view3d/abi.h`
and b891c133a `view.cpp:340–348,427–436`.

## Break-even with large tails and real placement constraints

G = simultaneous 4096 groups, Q = sum of reserved queue tickets.
By `cpp/render/view3d/src/tail_pages.h:11–14,35–39,76–93` and
`view.cpp:258–300,399`, keep all tickets and set the scratch prefix
to H=max(8A,81920G) bytes (at least one slice if that class can run).
Ticket storage starts **after H** in shallow and indirect tail, not
after 8P. Ensure G does not exceed floor(H/81920); reducing G means
more pages and argument triples. Keep original bounds on page work,
group counts and slot addressing. The 8Q suffix is still needed.
Use a fresh whole fill when reusing the local slot. Every actual
consumer must stay within a declared, initialized lifetime.

Compare one reused Heads slot, same queues, link and view sizes,
no other placement changes. Subtract H from 8P and charge the entire
256-aligned tile map **once** in Stream. The prefix delta is already
aligned. This is raw reservation arithmetic, not `frameCharge`: the
four parts round separately. These masks come from archived geometry
models; they are not native raster bounds. Counts at different sizes
are not one paired native sweep.

| f17 source | Tiles | H at G=1 | Map B | Net B saved vs paired | Largest G without enlarging H |
|---|---:|---:|---:|---:|---:|
| 320 draw boxes | 437 | 223,744 | 3,840 | 233,216 | 2 |
| 320 patch boxes | 247 | 126,464 | 3,840 | 330,496 | 1 |
| 320 fitted spans | 198 | 101,376 | 3,840 | 355,584 | 1 |
| 1920 patch boxes | 7,619 | 3,900,928 | 129,792 | 12,558,080 | 47 |
| 3840 fitted spans | 23,086 | 11,820,032 | 518,400 | 54,016,768 | 144 |

[Patch and draw inputs](2026-12-17-moving-frontier/routes.txt);
fitted spans from e9b084939 `cpp/render/view3d/tests/shutter/observed.txt`.
The former charge 42,112 vs 256 corner projections plus bounds and
scan. The latter verified a trajectory fit, not arbitrary new motion.
The fitted native 320 penalty of 322,048 B leaves **8,448 B**
(16 entire tiles) of margin at 247. Extra guards, uploads, or changed
reuse can lose that margin. One cold large ticket at P=57,600 follows
from ceil(P/131072); historical or retry demand can change it. No
claim about the sign of the margin at higher resolutions.

## Work that could reverse the choice

Mix L4's 600,386 moving links with the 247-tile model for sensitivity.
With 8 views the old seed costs 7,372,800 logical read + write bytes.
Zeroing just the smaller prefix costs 1,011,712. Against the
6,361,088 difference charge:

* 2,401,544 B of rank reads at build and up to 505,856 B of static
  head reads on first insertion. One map load per pixel at setup
  costs 230,400 B beyond the ordinary full write, before reuse.
* Count a full extra pair per allocated pixel in shallow. At one
  fetch per pixel that's 1,011,712 B; at four it's 4,046,848 B.
  This changes the balance from **+2,211,576 to −823,560 B** before
  any ticket clears. The existing shallow path has four lane readers;
  sharing explicitly requires communication and possibly a barrier.
* Filling the whole slot rather than just H adds 8×8Q B across
  the shutter. The fitted control sets 16,384 and 512 for the first
  two queues alone (`b891c133a:cpp/render/view3d/tests/pixels.cpp:861–873`):
  **at least 1,081,344 B** more. Charge also the once-per-exposure map
  upload, setup dispatch and bound discovery, rank decode, additional
  dependencies, divergent paths and every failed attempt. Cache hits,
  warp issue and copy engine overlap are not reflected here.

**Decision:** keep the immutable paired control first. Promote sparse
mutable heads only to an allocation comparison where the dense seed
limits concurrency and a guarded tile map already exists. Do not infer
a throughput win from the removed copies. For a fixed-camera shot with
no moving transparent writes at all, avoid the mutable lookup outright:
use immutable heads directly, still reserving queues and large keys.
Moving opaque depth alone never needs a new transparent list.

## Falsifiers for a private comparator

With static head tag T=2³¹, rank 1, static chain T|2 → T|1 → 0
and dynamic grants 5 then 7, expect (head,count)=(7,4) and
7 → 5 → T|2 → T|1 → 0. With no movers next step expect (T|2,2),
not (7,4). A request with no grant increments only the requested
dynamic count. Place ranks 1 and 247 at opposite corners of a map;
the last valid local address is 15,807. An inactive write is a
fallback, never slot zero. With G=2 the first ticket starts at word
40,960, **not** 31,616. At 4,096 static grants a further dynamic link
is a refusal, even if opaque hides all lanes; 8,192 static grants
must not alias zero. Pair these checks with the original short-pool,
coplanar, disocclusion and fresh-fallback controls before judging any
native arm.
