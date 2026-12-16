# Sparse strip preparation at the FrameDescription boundary

Private CPU producer; same inputs and admission as the [Worker replay](description.md).
Keep the existing colour-only contract, with an independently checked old
source and fixed epoch, sample pattern, extent and preset. A hit needs the
old image, **not** the old evaluator. This comparison stops before the
device consumes the program. No timing, codec or source-access credit.

The earlier `grid` counter measured dense construction **before** compaction.
A local hit actually wrote both that entire intermediate and the final
packed headers. Dense misses write a single full grid, not two. Here every
alternative with a local patch uses the [direct assembler](rows.md). No
policy changes, including for a complete selection with a small output.

### Interface for a private delivery comparator

Use the private [CMake include](targets.cmake) with the pinned Tier 0
source. Link `pq-worker` and include [consumer.h](consumer.h); neither
replay driver is needed. In namespace `palladion::pq`:

* Construct `ConsumerBook(w,h,n,4194304,16,true)` once for the original
  shot. Seed slot i from `Consumer input(*frame)` with
  `book.add(i,input,frame->digest,list,charges)` using the display list
  already expanded for fresh production. Use `book.hold(i,frame->digest,charges)`
  for an immediate repeat. Missing metadata is allowed.
* On the revision use the same N1 hit policy first. For a changed
  non-hold call `book.witness(i,input,get,&checked,frame->digest,16384,charges,false,true)`
  with **current** input and resource accessor. The caller supplies the
  original checked description digest, not an IR frame key or an image
  digest. Absence of a checked source means fresh. Empty optional means
  fresh; empty dirty set on a returned revision means use the old colour.
* For a nonempty revision `p`, construct `Rank((w/64)*(h/4),p->dirty)`.
  Then `Rows stats; auto packed = assembler.assemble(p->selected,p->dirty,stats);`
  with one `LocalRows assembler(pool)` per serial producer. Keep the
  revision alive through assembly. The owning packed program and rank
  survive independently; consume them in place of dense-then-compact.
  Empty replacements are explicit. Do not carry an override forward as
  a new seed, use a compact strip as if its x coordinates were absolute,
  or treat any colour shortcut as a pick result.

### Why no second geometry walk?

The proof already chose every changed draw and overlapping current draw.
The resulting list can contain invisible records. Stock preparation skips
zero-alpha and empty-path draws, so indexing masks by the original slot
would silently shift all later masks. Derive one u64 per **active** paint
from the control bounds already computed by stock flattening, using the
same whole-pixel horizontal guard as the support test. Outside its finite
range, keep all columns. Omit only complete draw-rows with disjoint masks,
never individual lateral edges. No support book fields added. All selected
draws still undergo expansion, flattening and bucketing.
