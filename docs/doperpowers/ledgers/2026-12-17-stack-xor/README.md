# Can moving-view visibility discovery avoid sorting the box events?

Private CPU [probe](scan.cpp), 7ebbc9fb3. From an assigned checkout:
`bash docs/doperpowers/ledgers/2026-12-17-stack-xor/run.sh`.
Same [point model](../2026-12-17-stack-classes/README.md), including
its limits on shading and sample ownership. Compare whole books:
ordered lane keys, four-lane keys, run boundaries, current draw and
row directory. A matching book implies identical input to the same
replay; this is not another device, colour or package comparison.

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
