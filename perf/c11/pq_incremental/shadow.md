# Does a colour hit skip opening-overlay preparation?

**Not when the graph also needs current IDs.** Promote one narrow
CPU experiment: retain a validated strip program by **scene step**
identity with source ordinals instead of baked entity labels. Rebind
those labels while packing. It can avoid parsing, stroke expansion,
flattening and strip construction on a later demand even when colours
hit but IDs must be regenerated. It cannot eliminate the graph's
second dense output. Don't put this lookup before graph demand.
The [bounded CPU check](#bounded-cpu-check) below tests the mechanism
under a synthetic input boundary. The graph and scene parts are source
derivations, not a deployed cache, hit-rate estimate or picking change.

## Where work survives

At **60a36a37b**, `cpp/graph/src/today.cpp:49–55,69–75,116–148`
builds a shared overlay node for a nonempty draw list. An absent
opening element is not the first *later* nonempty element. Only the
opening element contributes IDs. `instance.cpp:1292–1296,1323–1422,
1430–1460,1698–1708,1838–1854` makes a second, frame-local
production (a shadow) when IDs are demanded but the frame unit
doesn't itself produce them. A shadow has its own main output.
The regular composite still reads the shared colour on a Read;
a shadow reader can need shadow colour where the unit lacks main.
Never just suppress the declared write in the shader.

Concrete single nonempty broadcast overlay, normal unfused composite
in the frame unit, no retries, no carry. Counts are **per frame**,
not multiplied by broadcast length. The last column uses the separate
producer source below; no cross-pin executable assumed.

| Overlay answer | IDs | Main productions outside frame | In frame | Fresh section builds |
|---|---|---:|---|---:|
| Read | no | 0 | none | 0 |
| Read | yes | 0 | shadow + IDs | 1 |
| Keep | no / yes | 0 | main, plus IDs if asked | 1 |
| Publish | no | 1 | none | 1 |
| Publish | yes | 1 | shadow + IDs | **1**, not 2 |

At 1080p one resolve writes 33,177,600 B of Y5. Read + IDs still
writes that plus 8,294,400 B of overlay IDs. Publish + IDs writes
**74,649,600 B** across two resolves before final composition,
and packs two streams. No implication those allocations alias or
peak together. Read + IDs is not cheaper than Keep + IDs by number
of overlay resolves. A useful counter-test to a claimed ID speedup
is ordinary Keep, not just Publish. This doesn't price reuse by
other frames. On retry, carried IDs can stop demand; never count a
new CPU section per retry or per time a step appears.

Two independent source checks, neither run here:

* At the main pin `cpp/graph/tests/instance_test.cpp:4574–4601`
  expects no shadow for Keep and exactly the first view and overlay
  shadows for Read on its eight-step stand-in.
* At **c16551c37**, `cpp/render/overlay2d/tests/frames_gpu_test.cpp:
  147–169,493–554` constructs a new context each time for a held
  section at 160×90, one and eight steps, entity bases 10 and 500.
  It explicitly expects one strip build even on the second frame's
  Read, equal pictures and the second frame's IDs.
  `src/frame_data.cpp:67–88,107–154` deduplicates step hashes within
  that context, then call_once builds in response to sizing. The
  worker path cache (`src/adapter.cpp:78–97`) is not a strip cache.

## An ordinal survives two different filters

For validated descriptions in a fixed rendering and trusted immutable
resource domain, bind the **ordered step hash including the header**,
both frame_size float bits, output extent, Tier0 mode, sample pattern
and order, tolerance, wide width and exact producer/encoding epoch.
A false miss is fine. Use the scene's existing content trust, not
a new digest of display lists. A full frame digest over-invalidates
on unrelated background/3D edits. A list alone misses camera changes.
Entities enter neither list nor step (`cpp/scene/src/leaf4.cpp:
encode_draw2`, `hashes.cpp:117–140`). Don't use pointer equality:
`writer.cpp:2190–2221` can alias a resident step using a non-owning
shared_ptr. Only the current **description** pins all its records.

At seed, number the raw Draw2 entries from zero **before** filtering.
In a private adaptation let the transient Tier0 Draw.entity carry
that u32 index (decline if unrepresentable); tag the result as a
template, never a ready-to-use StripBuffer. It needs no sentinel.
This does not renumber real entities on any external product.

1. `adapter.cpp:100–162` skips non-showing InView strokes via
   composed_draw and expands the rest. Its diagnostic draw index
   already skips the suppressed entries. Preserve the raw index.
2. `cpp/render/tier0/src/strips.cpp:563–596` skips zero alpha and
   empty paths, then places the surviving index in Paint.entity.
   Offscreen positive paints can survive even with zero commands.
   A 16-bit paint rank is not a raw source index.
3. On *every* packing, seed included, use the context's first step
   with this hash. Replace the private index in each copied paint
   with that current raw draw's entity, zero included. Do not patch
   a shared cache entry. No raw pointer to a former description.
   Rebuild ordinary paints before any CPU pick or mirror too.

Counterexample to a shortcut: raw [suppressed stroke, transparent
fill, offscreen positive fill, visible fill] with labels [10,20,30,40].
Paints are [2,3] in ordinal form. A command naming paint 1 needs raw
draw 3, not 1 or the first emitting paint's rank 0. If its new entity
is zero, it still overwrites a prior ID on a covered position-zero
sample (`tier0_resolve_common.slang:82–93`). The foreground doesn't
become a hole in the 2D draw order. [Tiny](blank.md) also rules out
using final Y5 as a picking mask.

Equal keyed steps fix the exact active subsequence, coverage, order
and all non-entity paint fields under these assumptions. Step equality
is sufficient even if paint labels change independently on identical
geometry. **Decline** a changed alpha, geometry, header or context;
the proof is not a repaint test. Don't cache rejected or partial
sections, or mask missing resources in a new resource domain.
Keep partition validation, derived work counts and stream offsets
with the immutable template. Recheck current size limits. Only probe
on actual section build demand, pin an entry through its users,
and account for concurrent pins even after eviction. On miss use
the ordinary build, including named errors. A retry may reuse the
same context. A second context may not reuse mutable stream offsets
or device addresses.

## Price against a full strip replay

[Captured PDL stock rows](spans_captures.tsv), scale 1, 64×4,
1920×1080. These are already expanded inputs, not graph or scene
traces. For publication Y words, C commands and D data words:
S = 4Y bytes, P = (Y − 5×8100 − 2C − D)/12 paints. Packed arrays
cost S retained bytes with or without ordinal substitution; the
4-byte ordinal **replaces** the 4-byte entity. Count a hit as
copying S to Stream and gathering P source pointers and P labels
(12P logical B on a 64-bit host, excluding cache lines and checks).
A miss still makes the template, maps labels and packs; bypassing
retention doesn't make an unneeded probe profitable.

| Input | S | P | Gather B | Flattened segments avoided per prepared hit | Commands still sent |
|---|---:|---:|---:|---:|---:|
| math 0 | 338,096 | 83 | 996 | 4,411 | 1,178 |
| math 60 | 363,312 | 66 | 792 | 5,151 | 1,352 |
| math 119 | 387,784 | 81 | 972 | 5,815 | 1,653 |
| flat 0 | 33,784,904 | 10,055 | 120,660 | 539,155 | 218,893 |
| flat 30 | 34,039,448 | 10,055 | 120,660 | 538,726 | 220,315 |
| flat 59 | 34,287,880 | 10,055 | 120,660 | 538,220 | 224,225 |

Plus key, counts, uniforms, ownership, vector slack and index. Without
sharing the immutable arrays with the seed section, add S bytes of
cold retention copy. A 1 MiB payload cap holds any two listed math
entries but not all three (1,089,192 B); **32 MiB won't hold even
one** stock flat entry. The [span-interned](spans.md) flat 0 stream
would fit in 16 MiB (14,858,472 B) but needs the full cold hash and
comparison pass. No trace supports paying that just for IDs.
Neither replay reduces math 0's 301,568 lane-command tests or flat
0's 56,036,608. If only a single queried point is needed outside
the graph, use the existing [point path](point.md), not this replay.

The [older one-step Worker evidence](description.md) saw 6,919
adjacent digest holds in 21,407 original positions and 10,081
same-position equalities plus 3,002 other adjacent holds on revision.
These name opportunities to look for equal sections, **not** counts
of ID requests, nonempty inputs, unique sections or resident hits.
No credit for an ordinary Read without IDs. No reason to retain
every frame or eagerly touch its paths.

## Bounded CPU check

[One translation unit](ordinal.cpp) at **0c3f3015c**,
[output](ordinal.tsv). A finite seven-source program defines all
geometry, with labels in a separate array. Two independently owned
values, compared by every non-label input rather than a hash. Raw
suppression and demand are fixture inputs. Actual curve::stroke_draw,
Tier0 StripBuilder and CPU resolve, one worker, Hybrid64. No generated
scene types, graph/store, real resolver hit, package or shader.
This tests label rebinding after both filters, **not** key production,
resource validity, cost of scene evaluation or graph pruning.

* 160×90, width 159 on the last two cases. First reject stale labels
  and rank-as-ordinal on the same seed. Both matched colour and
  point alpha but each disagreed on **1,523 pixels** of opening IDs.
  A tiny foreground with current ID zero must replace a prior label.
* Four hits among ten deliberately constructed demands. Cold: one
  stroke expansion, 42 flattened segments, 6,508 B words + paints.
  Relabel, another set of labels, then return: four gathers apiece,
  **zero** new stroke or strip builds. Forced eviction restored the
  cold cost. Pan, stroke suppression, positive-to-zero paint alpha
  and extent change all missed. Last relabel on the shortened program
  hit with two gathers. Explicitly not demanding a section made no
  probe. This sequence was not sampled from playback.
* Every demand compared the concatenated five word arrays, paint
  bytes, strip metadata via same_content, float RGBA and point alpha
  bytes, merge count and every ID with a fresh non-ordinal build.
  The probe actually copies the StripBuffer for the mirror; do not
  count a copy-free path. Its entry lives alongside the current
  copy and the check's fresh oracle. No allocator or timing result.
  Rows after the negative controls: case, hit, builds, expansions,
  segments, paints gathered, logical bytes packed.

Reproduce on an assigned Linux CPU with an isolated temporary
directory, observing the host's admission rules:

```bash
set -eo pipefail
d=perf/c11/pq_incremental
clang++-20 -std=c++23 -O1 -fno-fast-math -ffp-contract=off -Wall -Wextra -pthread \
  -I. -Icpp/curve/include -Icpp/render/tier0/include "$d/ordinal.cpp" -o "$TMPDIR/ordinal"
"$TMPDIR/ordinal" | cmp - "$d/ordinal.tsv"
```

**Decision:** keep ordinal replay as a candidate for repeated
*demanded* sections, not an ID-only graph product. The next
discriminator is actual repeated, unpruned section demand under a
bounded host budget. Charge cold preparation, retained capacity
and each pack. Drop it if requests don't recur or the retained
copy costs more than the preparation saved.

## Would a different camera header still hit?

**Do not add a general second lookup on header changes.** A same-list
miss can be tested without accessing paths: apply the old and new
headers to the **current** ordered list. For every InView record,
compare composed_shows; for surviving records compare all bits of
composed_transform and, for strokes, composed_width. The scene-unit
map is header-independent. Direct and Own require no work. This
requires the old 56 B of header values, not just their digest,
and a matching list hash and fixed context. It can stop at the
first mismatch. Otherwise it costs a full list walk, up to two
affine compositions and twelve float narrowings per InView draw,
plus width and presence checks. A pass allows the same ordinal
template; it doesn't merge graph nodes. Use the exact functions at
60a36a37b `cpp/scene/src/compose.cpp:9–71`, not a tolerance.

Two arithmetic controls for identity placement with x translation
+1, header x scale a and x translation t, other axes unchanged:

* Comparing float headers first is **unsafe**. With t = −1,
  a = 1 and a = 1 + 2⁻²⁵ both narrow to 1, but the composed
  translations narrow to 0 and 2⁻²⁵.
* Inferring the whole box between two equal composed endpoints
  is also unsafe. (a,t) = (1,0) and (1 + 2⁻²⁴,−2⁻²⁴) both give
  float scale and translation 1 (ties to even). The mixed corner
  (1,−2⁻²⁴) translates by the preceding float. These are input
  counterexamples, not claims about visible pixel differences.

Bound the opportunity **only** for the old single-step comparison
against the immediately preceding position or same-position seed,
with identical remaining snapshot inputs (including view, 3D and
labels). Passing this check then implies equal projected snapshot
keys: the bridge emits precisely those surviving composed draws
(`cpp/scene/src/bridge.cpp:394–406`). The converse isn't needed.
In [description.tsv](description.tsv), fresh rows,
[the reducer](description_totals.py) counts extra projected-key
hits after full description equality. Across the 16 development
pairs, zero extra among 14,488 cold and 8,324 revision probes.
Even crediting **all** four extra hits on the separate zoom edit
saves at most 64 draws and 5,428 of 1,311,946 segments (0.414%)
over its 262 revision probes. The logs do not prove those four
have equal lists. This is not a bound for other donors, changed
non-overlay inputs, new packages or shutter positions. Keep the
cheap exact step lookup; don't pay to walk a moving list on this
evidence.
