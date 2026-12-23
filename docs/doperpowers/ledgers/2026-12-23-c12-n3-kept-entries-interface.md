# Kept entries in the frame graph: interface note

*2026-12-23, C12 N3. A proposal: nothing here is built, and kept entries are on hold (the plan, `docs/doperpowers/plans/2026-12-11-p1-c12-n3-frame-graph.md`, "Kept entries"). Written from the code at fa560cb75; nothing was measured for it. If the design is taken up, section 7 is settled first.*

This is the graph's half (`cpp/graph`) of "Kept entries (request `D`)" in N3's plan, whose "Binding" list applies.

**Terms**
- An *entry* is a run of bytes with a content key and an exact size.
- A *page* is one `gpu::Product` with one byte component, written once.
- A *maker* is a node that can draw entries.
- A *reader* is a node with an input port onto a maker.
- An *instance* is one frame's graph, made by `instantiate`.
- A *unit* is a pass graph recorded and submitted on its own: the frame's, or a published product's producer.
- *Stream data* is what the CPU writes for the frame's passes.
- The *resolver* is the graph's interface to the loop's store.

## 1. Types and calls

**The form.** `Form` gains `bool entries`. Such a form has one byte component. Rules checked at registration or lowering:
- The implementation that writes it has an `entries` function.
- The maker's kind is `Reuse::Frame`, has no ids port and is no root.
- Its work is not regional, recyclable, or an elided link of a fused form.
- A reader's port names the form explicitly. An "any form" port is refused.

**The statement,** a new optional function on `Executable`:
```cpp
struct Entry { ir::Hash key; std::uint64_t bytes; };           // key: content, client layout version, render epoch
struct EntryRead { std::uint32_t port, element, entry; };      // an entry of that input's maker, by its index there
struct Entries {
  std::span<const Entry> own;               // what the node can draw, each key once; empty for a pure reader
  std::span<const EntryRead> reads;
  std::span<const std::uint32_t> first;     // own.size() + 1: own[i] reads reads[first[i] .. first[i+1])
};                                          // reads before first[0] are needed whatever is drawn
std::function<Entries(const EntryContext&)> entries;   // EntryContext: nodes, width, height, frame. No learned capacities.
```
- The spans point into the frame's data, so a statement of 1,000 entries copies nothing.
- Readers state their reads with the same function. A reader without one needs every entry of the port. A fused form that contains a reader is a reader itself: it states its reads too, and the registry refuses one that does not, as it does for the fit check.
- **Members of one identity group must state the same entries,** as they already owe the same bytes. The loop reads the statement before a member is picked.
- For the loop, before an instance exists: `std::vector<StatedEntries> stated_entries(graph, canonical, plan, registry, preset, frame data)`. It sits beside `elidable_keys` and gives each maker's node and `own`.

**The resolver's call,** with a default body, so existing resolvers compile and answer "make for this frame" for everything:
```cpp
struct EntryPlace { std::uint32_t slot = kThisFrame; std::uint64_t offset = 0; };
struct EntriesRequest {
  std::uint32_t node; std::int32_t frame; std::string label;
  std::span<const Entry> entries;             // the whole statement
  std::span<const std::uint32_t> wanted;      // the indices asked, ascending
  std::span<const std::shared_ptr<gpu::Product>> held;  // a retry: pages this frame already reads
  std::shared_ptr<gpu::Product> replaces;     // a retry: the page the failed unit wrote; drop it
  std::uint32_t most_pages;                   // 16 less held
  bool fresh;                                 // tuning no_reuse: find nothing, keep nothing
};
struct EntriesResolution {
  std::vector<std::shared_ptr<gpu::Product>> pages;  // found, fullest first
  std::shared_ptr<gpu::Product> page;                // the new page, or null
  std::vector<EntryPlace> places;   // per wanted: slot < pages.size() found; == pages.size() the new page; else kThisFrame
};
virtual EntriesResolution entries(const EntriesRequest&) { return {}; }
```
- An empty `places` means `kThisFrame` for all.
- The resolver lays out the new page, since its index needs the offsets. Offsets are 256-aligned, in `wanted` order and without gaps, and the page's size is exactly their sum.
- The graph lays out the frame-local slot by the same rule.
- The instance refuses by name:
  - a found page that is not `Complete`;
  - a place outside its page;
  - a new page that is not empty or not the exact size;
  - too many pages;
  - a frame-local sum above `slot_bytes_limit`.
- If instantiation later fails, the caller abandons the new page, as it does a published product.

**What callbacks see.** `SizeContext`, `CpuContext` and `RecordContext` gain a view of the node's own entries and of each input's. It holds the statement, a place per entry, and `drawn(i)`. A maker sizes its scratch and writes its work list from this. A reader writes its page and offset table from it. Place numbers mean the same for both: found pages first, then the new page, then the frame's slot.

**What the loop reads back.** `Unit::pages` holds the maker node and the page the unit writes. It is separate from `Unit::products`, and `judge` does not read it. `Instance::entries` holds the answers and the found pages, so they live as long as the instance.

## 2. How the walk asks a maker after its readers

Today's walk goes depth first from the picture and can reach a maker before all its readers. The change:
1. When the walk reaches a maker, it notes it with the unit it was reached in and does not go below it.
2. When every unit's stack is empty, it takes the noted maker with the **highest canonical index**. Every input precedes its consumer in that order, so all its readers are settled.
3. The entries wanted are the union over its readers. A reader that is itself a maker counts only the entries it will draw.
4. It asks once. If something is missing, the maker is lowered and the walk goes below it. If nothing is missing or nothing is wanted, there is no work, pass, slot or CPU call, and nothing below it is reached for its sake.
5. Repeat. Anything newly found below, a producer unit included, has a lower index, so no maker is asked too early.

With no maker in the plan, the order of questions is exactly today's.

**Several units.** One call serves the whole instance, so a work keeps one set of sizes and stream data. If two units need the maker, both draw the union of what is missing. The first unit in submission order binds the real page, and any other binds a frame-local slot of the same size in its place. No unit waits on another's page.

**Work done again only for ids** (the graph's "shadow" productions) asks nothing. It makes everything for the frame, and reads only makers of its own kind.

## 3. How one pass writes both slots

No new slot space is needed.
- **The maker** declares `UseTemplate{SlotRef::output(), Write, compute}`. For an entries form it resolves to the slots the maker writes: the new page, the frame-local slot, or both. A later pass that adds to them declares `ReadWrite`, as today. The stream data gives each entry its slot number and offset.
- **A reader** declares `SlotRef::input(port, element)`. It resolves to all bound pieces, up to 16 found and 2 written.

**Does a varying number of pages fit `UseTemplate`? Yes.** One use template already becomes a list of graph uses (`RecordContext::uses[k]`), as a byte component cut into parts does today. The declaration names no count, so neither the plan nor its hash sees it.

The frame-local slot takes no part in scratch reuse, so its size never changes a graph's shape. It is never carried into a retry.

## 4. What the shape memo costs when the page count changes

The number of slots and uses is part of `gpu::shapeOf`, so a new count is a new shape. It is a miss once in the layer's derivation memo and once in the graph's L5 check. Which pages are bound, and their sizes, are not in the shape.

- **How many shapes:** at most 68 per maker in one unit (0 to 16 found pages, times the four ways of writing). Several makers multiply, but a run meets only the combinations it passes through.
- **What a miss costs,** from N3's report (`palladion-cpu`, busy host): validate and derive took 1.9 to 2.0 µs for a 2D frame of 5 passes, and 72 to 109 µs for a 3D frame of 76. L5's own checks come on top and were not timed apart.
- **When:** only when the count or the set of writes changes. A steady frame hits.
- Neither memo ever evicts. That is acceptable at these numbers.

**I would not pad.** If a figure ever asks for it, the resolver can round the count up with spare pages of its own: a page that no place names is allowed. They must be distinct products, since the layer refuses one product component in two slots.

## 5. Retries

- Entries found earlier stay found and are not asked again. Their pages are held.
- The rest are asked again, with `held` and `replaces`.
- If the page's writer was a producer unit that stands, the page stands. The frame's unit again makes its own copies and asks for no page.
- Stream regions already written are reused only if the places are unchanged, so the places join `StreamWrite`. A replacement page with the same layout has the same places and needs no CPU rerun.

## 6. What the plan has wrong or leaves open

1. **"Asked when the walk reaches the node, picture inward" is not enough.** It would ask a maker before some of its readers. Section 2 replaces it.
2. **Sixteen page addresses do not fit a push.** They are 128 bytes, the whole limit, and the readers' pushes are nearly full: `ComposePush` of `cpp/render/coverage2d` uses 104, and the push of `cpp/render/regions/src/composite.cpp` all 128. An address exists only while a pass is being recorded, so CPU work cannot supply it.
   - My proposal: `RecordContext` also gives the work's stream spans, and each pass writes its addresses into a row of its own there. The layer allows stream writes while recording. It costs no GPU pass and is redone on every recording. Each unit has a frame of its own, and so a stream region of its own; within a unit each pass needs its own row. The plan now has this as a row by itself ("A table a pass writes as it is recorded").
   - The alternative is an extra pass that stores addresses, as `cpp/render/regions/src/composite.cpp` does. It would put a pass in every frame, including one that lacks nothing.
3. **A page's `Complete` state does not mean it may be trusted.** If the page is finished in an accepted segment and a later segment makes the unit retry, the layer still calls it `Complete`. The loop must drop every `Unit::pages` of a retried unit itself.
4. **"An attempt's answers hold, retries included" can hold strictly only for found entries.** The replacement page can be refused for room. Those entries then go to the frame's slot, and the retry's reservation grows by them. The loop must allow for that growth. It can make it rare: with `replaces` in hand it passes the old page's charge to the new one, so only the device can refuse.
5. **"One node a nesting level" needs a definition of level.** Count from the innermost picture outward, so that the level follows from the content. Counted from outside, one picture used at two depths belongs to two makers and is drawn twice. A reader then has a list port with one element a level, and an outer maker reads every lower level.
6. **Gathering reaches inward.** Remaking an outer picture makes its inner ones wanted again, and any that are no longer kept are drawn too. It needs no mechanism in the graph, since the store simply answers "make and keep", but the cost belongs in the gathering measurement.
7. **The graph cannot see that a reader's product key covers the entries.** The maker needs a `Hash` parameter that digests its entries' keys. I would supply `entries_digest(own)` and let the check harness compare the two, along with the "each key once" rule.

## 7. To settle before anyone builds

| Question | With whom | My choice |
|---|---|---|
| The `entries` signature, and the resolver laying out the page | light-transport, the loop's plan author | as in section 1 |
| Page addresses through stream spans at record time (6.2) | light-transport, N5's owner | yes |
| Level counted from the innermost picture (6.5) | light-transport | yes |
| The loop drops a retried unit's pages, and allows growth when a replacement is refused (6.3, 6.4) | the loop's plan author | yes |

**Tests, if it is built.** `LocalResolver` gets a plain map, and hooks that force an answer, scatter entries over pages, refuse a page and evict. The cases are those of the plan and of the brief for this branch, through `pld_graph_reuse_check`. I would add a maker reached before its last reader, two units sharing a maker, and a page completed before a later segment's retry.
