# Keeping discovery across two changes to Screen

**Keep the row stream for this preview; don't infer a dense-frame
speedup.** On the fixed 180×90 crop a 34,452 B immutable stream replaced
three rounds of hierarchy traversal by one, including potential reveals
that never became visible. It saved far more hierarchy and row work than
triangle setup. Most of the *remaining* geometry search in these
receipts by box count is opening rays, not shutter discovery.

Private CPU experiment on NovaZeeke's Japanese Classroom via Benedikt
Bitterli (CC BY 3.0, retain the modified geometry and licence at
`01fd2283d:perf/c11/library/classroom/` and the AgX notice). Paths here
are relative to `docs/doperpowers/ledgers/2026-12-20-classroom-joint/`.
Use the **ribbon** section of `fba7efefe:window.counts` only, from
`ribbonBuild` through `PASS ribbon`. Assembled source `73b013cd6`
includes [ribbon.cpp](ribbon.cpp) and [ribbon.h](ribbon.h) from
`9d370e6d6`. No group certificate is applied in these numbers.

Illustration 200/201, APPROACH_LIFT 35 → 105 → 70 (A → B → C), all
16,200 xy in [896,1076) × [344,434). Same 16 ordered moving Classroom
poses on 59/60 across edits, paired by slot, not absolute time.
Geometry, triangle order, projection, camera, arithmetic and addresses
are immutable. Do **not** reuse the result at an adjacent pose. See
`73b013cd6:COMPACT.md` for the compressed source, exact dual picture,
tagged opening and sealing rules. No production or device changes.

## What is cached

Construct the stream before opening Screen. Apply the five canonical
row gates to the original triangle endpoints before intersecting the
crop. Keep every admitted span in BVH emission order within its pose
and row. A new mask can collapse several different left endpoints to
one request rank, so sorting by x could silently reorder inputs.
One u32 stores 17 source-ID bits, eight start bits and seven low bits
of length minus one. Lengths over 128 must start at or below 51, so
encode the high bit by adding 180 to the start. Controls cover all
16,290 intervals, overflow rejection and a right-edge reveal with holes.

The 7,165 words and 1,441 u32 offsets cost 34,424 B before vector
and alignment. Construction also paid 67,488 B in builder buffers,
27,040 B of growth copies and 28,660 B of flattening. No owner lists,
proofs, transmitted light or hidden opening hits persist in this stream.

| Actual publication | A | A→B | B→C |
|---|---:|---:|---:|
| Endpoint outputs processed | 32,400 | 25,027 | 20,995 |
| Nonopaque pixel-poses | 61,992 | 21,502 | 9,502 |
| Spans read / kept | 7,165 / 5,021 | 7,165 / 5,574 | 7,165 / 4,741 |
| Active ID visits | 187,928 | 65,843 | 28,705 |
| Apertures opened | 64,395 | 22,025 | 9,742 |
| Unproved: full clipping | 801 | 172 | 80 |
| Signed Boundary integrations | 2,688 | 3,571 | 2,207 |
| Total retained bytes including stream | 1,478,356 | 1,625,739 | 1,602,253 |

**Equal-mask fresh discovery**, not comparison to an artificially
full update: `ribbonUntaped` traverses anew for each actual request
set. The start lists matched in order, ID, rank and end at all 15,336
events. This makes the remaining local work common, not an extra charge
against one arm. The [deferred aperture solver](SELECT.md) actually
drives the cached path here. Each early result was checked against eager
setup and reduction, and every ordered clip input on escalation against
eager setup. All still evaluates signed transmission on every visible
Boundary, even on certified squares.

| Discovery across A+B+C | Untaped | Stream incl build |
|---|---:|---:|
| Node boxes | 34,618 | 12,424 |
| Leaf triangle visits | 9,333 | 4,000 |
| Bound projection divisions | 172,924 | 64,736 |
| Gate setups | 384 | 352 |
| Row attempts | 34,560 | 13,500 |
| Row gate tests | 138,240 | 55,173 |
| Rank calls | 128,246 | 123,668 |
| Rank popcounts | 93,019 | 93,019 |

A alone took just 128 untaped setups and 46,080 gates. By prepaying
all rows, the stream costs more than one cold search in both measures.
All 1,440 rows were read each stage, 85,980 B total span reads. The
replay also initializes a 415,328 B temporary ID map per stage despite
only 96 touched triangle-pose plane records per stage. A local ordinal
dictionary is worth considering: at most 352 u32 source IDs here plus
offsets, keeping the same span width if the ordinal fits. Not measured.

Independent untaped full B and C rebuilds were opened after C sealed.
Both matched all 259,200 input records and 32,400 endpoint results,
including exact linear and continuous colour and tagged picks. Peak
RSS with controls was 73,474,048 B under a 960 MiB Linux AS limit.
Resident totals exclude the immutable scene, temporary decode, working
sets, B snapshot and audit logs. Zero metal calls and no eraser
contribution on this crop limit its lighting coverage. Counts do not
measure execution time.

## Optional group proof: keep for dense, coherent surfaces

`a65fd71c9` with `-DPQ_RUN_PROOF` ([solver](runproof.h) from
`9e268f7ff`) → `199d5fc2a:sheet.counts`, `runControls` through
`PASS runproof`. On adjacent requests with identical active IDs,
bound the rounded ray components over the run before dotting. Require
a full aperture and strict depth dominance over every rival for every
pixel. On failure use the single-site solver. Only the owner is shared:
even the 5,624 certified Boundary members still pay for their own
signed transmission and shading.

Of 92,996 visible pixel-poses, 86,765 belonged to runs of length ≥4.
The proof accepted 3,659 of 3,820 runs: **44,755 / 18,793 / 7,828**
sites on A / B / C. All 161 refusals were depth bounds. Although the
post-hoc audit found the same strict owner throughout each attempted
run, 15,389 members still fell back, 15,310 of them on A. Equal endpoint
winners alone would not rule out a nearer interior sliver.

Across the chain, local depth + edge dots fell from **570,962 to
177,086** including failed proofs; active expiry tests from 269,335 to
9,617. Charge 87,112 start checks, 22,758 end bounds, 7,640 endpoint
rays, 34,380 support selections and 96 B peak interval scratch.
All 1,053 full clips remain. The original receipt agrees on both dot
components and expiry controls at each stage. Ungrouped active lists
and eager inputs or strict cuts were checked per member; fresh B/C
remained exact at unchanged retained bytes. This flat crop does not
establish the benefit for shorter, interleaved or depth-crossing runs.

## Opening work is separate

[Refill](refill.h) uses the exact integer opening and the stock label
there, not a visibility polygon at a midpoint. With no stock winner,
inherit a prior underlying selection at the same xy and opening; query
only lane zero on cold or on a Screen-to-underlying switch. This
specializes to the current selected result, not to exposing all four
underlying hits. The verifier independently traces all four lanes, checks
each actual refill ID and depth bit and compares both full tagged images.

| A / B / C | Dispersed | Contiguous |
|---|---:|---:|
| BVH rays queried | 16,728 / 293 / 119 | 7,198 / 2,350 / 616 |
| Underlying selections inherited among touched endpoints | 0 / 82 / 81 | 0 / 139 / 200 |
| Lane-zero rays for independent label-first fresh B / C | 16,775 / 16,723 | 6,941 / 5,514 |

Dispersed source `4c23cfa60`, receipt `43fa21563:compact.counts`,
same sample count but one xy per 128 display pixels. The last row is
derived from full fresh underlying-or-sky counts, not the deliberately
more expensive four-ray verification. Contiguous A+B+C paid 6,515,066
boxes and 1,420,736 triangle tests for 10,164 opening queries. No hit
bytes were resident. Separate contiguous query audit logs held
131,120 / 65,584 / 16,432 B. Do not charge them to replay.

### Compile candidates for a localized opening, not hits

**Keep [openplan](openplan.h) for a small crop with few candidates.**
Source `7545a66ca` combines `-DPQ_OPEN_PLAN` with `-DPQ_RUN_PROOF`.
Read `bcf29f06d:glint.counts` from `openControls` to `PASS openplan`.
Despite the file name, this block uses the original moving camera
(zero metal), **not** the fixed chair camera used by the later lighting
trials. The run-proof counts match `199d5fc2a` at each stage.

| Same requested rays | A | B | C |
|---|---:|---:|---:|
| Ordinary BVH boxes | 4,583,340 | 1,537,098 | 394,628 |
| Planned leaf entries tested | 141,195 | 45,003 | 12,093 |
| Ordinary triangle tests | 993,953 | 343,441 | 83,342 |
| Planned triangle tests | 103,721 | 36,015 | 9,260 |

The control matches the prior refill bill on all 10,164 rays. Add a
single build: 1,536 box tests over two ray hulls, 470 primitive setups,
2,394 sign dots. Retaining 35 + 38 candidates costs 11,312 B and no
hit storage. Replay scans 371,079 records in original traversal order
and tests each surviving leaf against the incumbent once. Including
build, box tests fell from 6,515,066 to **199,827**; point triangle
tests from 1,420,736 to **148,996**. These are unlike work units, not
timings. A wide hull with many surviving triangles could lose to the
BVH because every query scans its entire list.

All requested and all 32,400 crop lane-zero IDs and depth bits matched,
including hidden sites in the separate audit. B/C matched fresh. Ties,
signed zero, edge hits and sky have synthetic controls; actual queried
rays had no ties, edge hits or sky. The separate chair centroid study
**failed strict B support** on four primary and five raw steps despite
`postAddCodeBound=0`. Its bounded-output pass is not a strict pass or
an opening-plan result.
