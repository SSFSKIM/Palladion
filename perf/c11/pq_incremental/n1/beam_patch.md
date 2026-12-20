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
* `whole_site_poses` is the actual conservative replay domain.
  `changed_poses` is a source-difference count, **not** a valid
  independent shading schedule. A changed step can split or join
  neighbouring packed runs, changing the tone-map operation. Even
  with an immutable view, reuse below the site level needs a separately
  priced representation of the ordered per-pose inputs.
