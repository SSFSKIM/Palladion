# A sparse Screen revision is not a patch to the final picture

[The private packet](beam_patch.h) connects an independently rebuilt
set of Screen histories to an immutable decoded [original](beam_wire.md).
The sender has **no original records**. It receives two independently
sorted lists of sampled pixel coordinates in the union of old and new
geometry support, including erasures. For exposure f it may inspect only
records 8f through 8f+7. Neither the other exposure's default values nor
a future full revised render are valid inputs to discovery.

The outer orchestrator must bind the patch to the exact original,
revision, extent, step grid, sample positions and settings. The packet
is not self-authenticating. Produce COLD and PATCH separately, seal
PATCH before FRESH exists, and compare against FRESH only after the
receiver has produced its result. A changed backdrop is **not** covered:
the unchanged moving Classroom must have the same ordered poses.

## Packet and receiver

The little-endian BPR1 body starts with its magic and two 16-bit block
counts. Merge x-major addresses, encoding a nonnegative gap and two
presence bits in one variable-length integer. A present block starts
with two update masks (eight stock records and eight owner labels) and
eight two-bit transmission tags. Raw updates carry a byte selecting
which of the eight half words follow, not just colour/area. Owner
updates include transitions to zero. Boundary lists use the cold fan
codec's binary64 tokens. Only exact ordered-bit equality permits a
reference to the last boundary in the same eight-step block. Nothing
refers to an omitted block. An empty update is an eight-byte packet.

The decoder checks coordinates and counts against the prior, rejects
duplicates, out-of-domain and truncated data, and compares supplied
records before any shading. An exact record contains:

* the eight packed words (including four point alphas),
* the original resolved owner word, even when the colour is unchanged,
* transmission type, fan count, and every ordered endpoint and signed
  weight bit. A geometrically equivalent reordering can cost a false
  miss, not a false hit.

Only sites with nonzero masks reach the rerenderer. Supply a complete
16-record site there; inherit a missing exposure from **COLD**. Return
the prior index and exact 16-bit mask in the same order. Never modify
the donor. The controls distinguish a single changed point half, an
owner-only change, a one-ULP weight, signed zero, a reordered list,
a type-only change and an erased boundary. The raw-only negative
`0f02e96e7` cannot make these distinctions. The positive is `cc4c4e19d`.

## Interpreting the bills

* `patchEncode`: addresses paid once per union site, blocks paid once
  per supplied exposure. The number of submitted records is eight
  times the block count. Header, address/presence, stock, owner, type
  and geometry bytes partition the actual file. Input construction,
  admission and sealing are separate work.
* `patchApply`: validate prior address order, search the prior, then
  compare only the submitted records. `labels_and_raw_B` is one side's
  logical width, not both reads or fan data. Input validation and
  vector ownership also cost work. `delta_B` includes reserved capacity
  for the possible changed sites and fan storage in the actual output;
  scratch conservatively charges sixteen times the largest temporary
  decoded fan capacity. Keep the donor and file live separately. Do not
  add the delta twice when its vectors move into the shading driver.
* Raw, owner, type and fan changes can overlap. `same_raw_changed`
  includes any change despite unchanged packed ink; `only_transmission`
  also requires the owner to match. `both_visible_same_transmission`
  includes **unchanged** submitted poses. It does not measure reuse of
  light at changed sites. `affected_frames` counts changed site/exposure
  pairs, not distinct rendered frames.
* `whole_site_poses` is the one-shot driver's conservative replay domain.
  `changed_poses` is a source-difference count, **not** a valid
  independent shading schedule. A changed step can split or join
  neighbouring packed runs, changing the tone-map operation. Even
  with an immutable view, reuse below the site level needs a separately
  priced representation of the ordered per-pose inputs.

## A second edit needs the current histories, not the first delta

In the one-shot receipt
(`fb5f9e368:docs/doperpowers/ledgers/2026-12-20-classroom-joint/revision.counts`),
the first patch submitted 1,108 addresses, of which 755
changed. At 721 poses with unchanged packed ink something else changed;
709 of those were owner-only. The receiver cannot just save the revised
colour. Nor can it compare a second patch with the original: a return
to an original value must be reported as a change **from B**.

[Store](beam_store.h) replaces the immutable donor in that experiment,
not the wire format. There is one slot per address in the original
order. The fixed address and mode byte share a word. Each nonempty
remainder of a [cold site body](beam_wire.md) has its own exact-length
allocation. The first scan decodes and validates one site at a time to
locate those boundaries. No full decoded donor is created by the store.
The initial render may still request every address and build a temporary
batch; price that separately.

On each link, the same merge decodes one prior site per submitted
address, even for a one-exposure submission. It validates the complete
packet and returns the same sorted delta. Only then does the store
replace the **changed** bodies, taking any missing exposure from the
current donor. Predictors never cross addresses; changing a body length
cannot move another slot. Each replacement frees the displaced bytes.
No prior packet, list of patches, decoded neighbour or underlying view
sample survives in the store. The paired driver can use the nonempty
bytes of each mask to replay whole changed exposures (`8 * affected_frames`
poses), without misinterpreting individual source changes as independent
shading work.

### What survived the second edit

The stratified run (source `4c23cfa60`, receipt
`43fa21563:docs/doperpowers/ledgers/2026-12-20-classroom-joint/compact.counts`)
compared both links with fresh after C was sealed. Both links matched
all 259,200 records, adjacent masks and 32,400 paired output endpoints.
There were 7,265 records changed twice, 3,202 of which returned to A.

| Source receiver | A | A → B | B → C |
|---|---:|---:|---:|
| Incoming bytes | 416,281 | 48,730 | 51,431 |
| Prior bodies decoded | 0 | 1,108 | 1,036 |
| Bodies replaced | 0 | 755 | 636 |
| Poses shaded or rejected as opaque | 259,200 | 11,304 | 9,160 |
| Live tails | 8,111 | 8,068 | 8,105 |
| Tail bytes | 377,905 | 374,196 | 377,112 |
| Resident source bytes | 637,321 | 633,612 | 636,528 |

At A the indexer and initial renderer each decoded 16,200 sites.
The returned deltas at B and C occupied 1,737,224 and 1,640,592 bytes
respectively, more than the persistent source. Do not interpret the
resident figures as peak memory or a time ratio.

When B was not needed as an output, retaining the **last supplied
block per address and exposure** cost 52,090 bytes instead of 100,161
and reconstructed C. Using the last packet alone left 268 records
stale, including 20 wrong opening labels. The last packet overwrote
2,052 earlier blocks but did not supply the other 132.

### Reading the resident bill

* `resident_B` = object + directory capacity + current tail lengths,
  excluding allocator overhead. `tails` counts live tail allocations.
  `peak_resident_B` includes simultaneous old and incoming tails during
  replacement. The deep copy of B for later audit is not a live input.
* For an independent size check after both seals, subtract 16 bytes of
  outer header, 4 bytes of count, address bytes and one mode per site
  from the corresponding fresh file. The result should be `tail_B`.
  All three sizes above agree. The directory and object added 259,200
  and 216 bytes respectively at every stage.
* `indexed_B`, `donor_B`, `written_B` and `lookup_B` count compressed
  site bodies including modes, not memory traffic. Lookups are explicit
  caller requests since the last load or apply. Prior lookup scratch
  is additional to `patchApply` scratch. Re-encoding occurs after the
  merge; its writer peak is a separate phase. The input packet and
  returned delta are transient, and the latter's moved storage overlaps
  the driver's source batch and index, not another full copy.
