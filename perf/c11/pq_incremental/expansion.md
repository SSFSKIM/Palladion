# P — earlier than stroke expansion

5e4ddf6fe on [F](bounded.md). One **retained expanded source**; this is
not the later bound-only revision arm. Hold the source snapshot as part of
the 64 MiB base payload. A fill reuses the local path before placement;
compute the new transform and rebind rule, paint and entity. A stroke can
reuse an outline only under the same device placement and style **and**
the same scene-map input to coincidence testing. Geometry uses verified
resource identity or exact inline verbs and f32 point bytes. Unequal list
sizes, a different extent or frame width, unavailable base, cooldown or
more than one quarter incompatible slots take complete stock expansion.
Other misses are gathered into one transient FlatBuffer for the same
stock overlay_lists. Keep paint order, copying each distinct borrowed
path once if rebasing and releasing the previous base. No borrow chain.

The control required the same placed result under edits to transforms,
stroke scene map, width, cap, join, opacity, fill rule, inline vertices and
entity. It failed on the full-list version ("unchanged local path not reused")
and passed on P, including after the old owner was destroyed. Each position
checked the entire expanded list against independent stock expansion before
checking against fresh stock strips. Native 1080p, commands mode, full shot
or paired mode as in A. Flight 174..191 also passed pixels mode. Use
`table.py R P` for [counts](expansion.tsv). Resource and inline geometry
are valid and finite by the evaluated-snapshot contract. Not a validator.

Six original timelines, 5,726 positions (1,157 holds). Of 1,090,666 draws
on non-holds, 307,907 reused a path. **89,155 / 481,328 strokes** avoided
expansion. 567,479 slot comparisons, 5,892 paths copied at rebase, 3,075,540
bytes of subset FlatBuffers in addition to 143,877,888 bytes of common
snapshot input. The original pin's max_host_pinned, max_input and max_recipe
fields **exclude a leftover gathered draw vector** on partial expansion,
found in independent review. Do not use those historical fields to size
retention. The follow-on releases that vector before charging the base.
Neither accounts for allocator/deque overhead or transient FlatBuffer
object trees. Counts alone don't promise a speedup.

* vertex_form skips 8,176 / 9,065 stroke expansions, mvt 22,612 / 38,595.
  But physics skips only 3,716 / 83,946, and copies 4,061 paths.
* Flight edit with a resident original: 271 matching positions, 89 local.
  **534 instead of 105,376** stroke expansions (six per changed revision),
  196,779 / 197,313 paths reused. The 18-position window alone needs 66
  new expansions vs 13,024. Transform changes can still invalidate raster
  even when the local path remains reusable. Cold seeds for the full
  independent-pair experiment cost 426,240 stroke expansions and 2,916,000
  output cells on both sides. Don't silently assume all those expansions
  remain resident during a real later revision.
