# Can moving-view visibility discovery avoid sorting the box events?

Private CPU [probe](scan.cpp), 7ebbc9fb3. From an assigned checkout:
`bash docs/doperpowers/ledgers/2026-12-17-stack-xor/run.sh`.
Same [point model](../2026-12-17-stack-classes/README.md), including
its limits on shading and sample ownership. Compare whole books:
ordered lane keys, four-lane keys, run boundaries, current draw and
row directory. A matching book implies identical input to the same
replay; this is not another device, colour or package comparison.

## Result: take the binned control seriously

[CPU observations](observed.txt). Both alternatives agree with sorted
discovery at **all 61** changing placements (including opening) at
width 320 and four builds at 1920. No fallback there. The short-row
case refused without publication. In stress, the shared face, edge and
corner each give two box hits. The axial and opposite-octant cases
refuse; the sorted first draw changes 5 → 8 → 8 across the sign test.
The same-plane contact would erase colour to zero despite a front
draw of 192. Conversely the adjacent-interval case changes draw while
the colour delta correctly vanishes. No such cancellation occurred
in the gapped fixture.

| width / pose | sorted comparisons | binned edits | 64-bit rank words counted | XOR scan + carry (32-bit) | nibbles inspected | XOR / bin peak B |
|---|---:|---:|---:|---:|---:|---:|
| 320 / opening | 785,596 | 71,186 | 158,184 | 453,784 | 391,419 | 8,736 / 11,024 |
| 320 / orbit, 30 builds | 23,413,724 | 2,108,036 | 4,684,420 | 12,920,406 | 11,197,774 | 9,136 / 11,496 |
| 1920 / opening | 4,867,700 | 439,154 | 975,946 | 4,165,820 | 3,582,048 | 13,656 / 14,984 |
| 1920 / 135 | 4,936,948 | 443,498 | 985,582 | 4,115,338 | 3,564,990 | 14,008 / 15,472 |

Both pay the same discovery and sparse-directory work, including
439,154 marks, 259,200 mask words and 136,881 changed columns at
1920 opening. XOR adds 548,988 deposits there. Its nibble loop alone
visits almost as many positions as the original's 3,664,114 active
entries. The serial control needs only a few popcounts and shifts per
endpoint but depends on the previous key through as many as 170 slots
in one lane of a row at 1920. Prefer **binning** to reduce work; test
the prefix only if its intra-row parallelism matters more than that
work on device. Its smaller observed scratch does not prove admission:
the configured event limit can exceed those peaks.

## Admission before XOR

Take coordinates in the directions **away** from the camera. In the
tested octant those indices are 5−x, y, 5−z. Require each entire
coordinate slab to end before the next begins, for every axis. Moving
the (5,0,5) corner extends only the first slab towards the viewer.
Along any ray those three indices cannot decrease; distinct hits
advance at least one. Their sum therefore gives strictly increasing
plane numbers from 0 to 15. This is a partial order, not a projection
of centre depth. Check the view octant on every build.

Each plane holds one 4-bit label from 1 to 9, and at sample zero a
separate byte of draw identity. XOR the same bits at interval entry
and exclusive exit. A prefix over x reconstructs the stack with holes.
Remove zeros **stably** before interning. Equal labels touching in the
same plane can cancel at their boundary: preserve the draw bits and
insert the boundary even if its colour delta is zero. Two overlapping
equal labels would cancel over a *region*; no final range check repairs
that. The slab proof excludes separate boxes, and a per-box, per-lane
interval check rejects overlapping faces before any row deposit.
The CPU screen inequalities are not a native edge-ownership proof.

Refuse other octants, near axial directions, shared slabs, face
ambiguities and excess events. Publish only after the entire build
succeeds. In a renderer rerender unadmitted cases by the general
ordered path, not by the lattice order. The stress oracle uses a
closed ray slab per box, including point tangencies and descending
draw on tied depths; it exercises contacts, not native fill rules.
The forced short row checks transactional refusal, not full retry cost.

## Controls and charges

* Original: sort all endpoints within the row and re-enumerate each
  active rank for all four lanes at every boundary.
* Both alternatives: same endpoint equations. Mark touched x bits in
  separate lane directories. Exclusive prefix counts over their words
  give sparse slot addresses. Gather the last slot through x at each
  boundary in the union. Endpoint at width closes implicitly.
* Binned serial: two heads per lane slot. Apply departures first.
  Count earlier occupied ranks in up to four 64-bit words and shift
  nibbles to insert or delete directly. No full re-enumeration. Each
  lane is sequential along x. The host also checks these results
  against the XOR path slot by slot.
* XOR: one 32-bit logical deposit per endpoint for the label and one
  more on lane zero for draw. Scan each 64-bit field in groups of 32
  with doubling strides and a serial intergroup carry. `scan32` and
  `carry32` count component XORs. `compactions` counts nibble positions
  inspected up through the last nonzero one, not just hits.

Scratch estimates per row: one packed 32-bit word per endpoint
(pair adjacent, kind recoverable), four directories of bitmask and
base words, then either two u32 heads per slot plus one u32 link per
endpoint, or eight bytes per slot plus sixteen per lane-zero slot.
No allocation padding, register state, dictionary space or group
communication priced. A direct dense XOR row would require 48 bytes
per pixel before endpoint storage. A native comparison would have to
charge scans, contention, group barriers, placement of hash tables,
carry chains, retained occupancy and retries. No timings.
