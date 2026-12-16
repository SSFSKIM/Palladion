# Witnessing the consumer's frame, not the producer's private leaves

This is an offline CPU consumer of real `scene::Worker::describe(position,1)`
at af966fac2. The worker does **not** expose all its identity leaves. The
candidate at 14b4f48f0 reads only the public immutable description, current
resource accessor, original checked colour key and a bounded sidecar. It
has no previous package, evaluator, path, pointer identity, strip recipe
or old snapshot input. As in [SupportBook](book.md), old **output** must
actually be available and verified before use, and the fixed render epoch,
extent, transparent one-step overlay and sampling preset must match. Never
serve a pick from this proof. No change to N1 or public identity.

### What is equal?

One entry per position, with chronological [adaptive widths](witness.md),
4 MiB per shot, and the same ordered search, gathering and fallback as
[the prior arm](order.md). The stored source key is the description digest;
the two section guards are the already supplied view and empty-3D hashes.
They do not say whether anything moved in the overlay.

At each non-hold, walk the step in paint order, dropping only strokes
suppressed by `composed_shows`. For an InView draw, call `composed_draw`
before encoding. This includes the narrowed transform, scene-unit map and
effective width; a change to just the header can change all three of
visibility, position and width while leaving the list root equal. For Own
and Direct use the record itself. This is the exact interpretation used
by `scene::to_snapshot`, not a claim of bit equality to the old evaluator's
different floating-point association. Trust the same content hashes for
generated geometry and resources as the producer.

One private BLAKE3-256 per ordered group over the domain
`pq.composed-draws.v1` followed by length, entity (both u32 little-endian)
and `scene::encode_draw2` bytes per record. No per-draw canonical hash or
walk of inline geometry for identity. Short groups also compare length.
This is a fresh encoding pass, **not** a free digest. For each selected
subset only, gather current pointers in order under the current header,
use the public snapshot bridge on that subset and pass it to stock Tier 0.
The caller holds the immutable current description through this synchronous
operation. No borrowed pointer remains in the book.

### Paired comparison

All arms receive the same descriptions. After the seed pass the original
worker is destroyed. During revision the candidate decides before any full
current snapshot is built and before the control worker describes an old
frame. A separate original worker is present only for the prior-snapshot
control and verification. Every admitted patch is checked against fresh
commands through actual packing, including clears. The verifier optionally
resolves float RGBA and four point alphas. A dense fallback pays for the
fresh build **and** any wasted proof and preparation. Dense grid allocation
on the selected list is still charged, even if only a few cells are written.

* **consumer:** composed groups above. Full bridge for cold non-holds and
  dense misses. No full bridge for local hits; count subset bytes separately.
* **auto:** e401aefbd logic on the full projected IR; full current bridge,
  canonical key and section guard, draw hashes and group reductions.
* **prior:** f48b0849e logic; also regenerate old description and snapshot
  on a supported probe. Smaller book, finer matches.
* **fresh:** same non-hold schedule, always full bridge and stock strips.

All gate on N1 equality first: same-position original on revision, then
immediately preceding position in this pass. The IR controls here measure
processing **after that common gate**, not independent IR-keyed caches.
`ir_only` and its draw, segment and write columns count where the projected
IR key would also skip work (after a bridge and key calculation) despite an
N1 miss. `legacy_differences` compares projected IR keys with the supplied
C11 evaluator stream, not N1 digests with IR hashes.

`full` and `prior` count full current and old bridge bytes; `gathered` counts
subset bytes. `rehash` is additional IR section scans inside the proof, not
formation of the expected IR frame key or the shared description itself.
`encoded` and `bytes` count records and actual domain-prefixed input bytes
hashed by the consumer. `used` is peak sidecar payload, not RSS. Extra scratch
includes a pointer per raw record (observed vector capacity in bytes under
`max_pointers`), a fixed 16-record encoding buffer, and the ordinary digest,
matching, damage and subset-build scratch. Neither the benchmark harness's
three simultaneous books and manifest pairs nor the independent verifier
are part of any one alternative. No device, timing or delivery claim.

### Challenges at 1080

* The original raw-record test failed as intended: a shared list digest
  concealed camera motion. Eight independent procedural pairs on the
  composed version, `--cases`, use the real description builder, not the
  package worker. A 0.12-pixel pan and a one-pixel pan both decline with
  all four draws changed and 8,100 cells written. Moving an opaque green
  blocker reveals the underlying red draw; the consumer prepares two of
  four draws, eight of 28 segments, writes 64 cells, and builds 592 bytes
  of subsets instead of also projecting 876 current bytes (auto) or
  876 current and 876 old (prior). Changing just inherited stroke scale
  writes 38 cells; a vanishing stroke replaces 34 cells with empty. Local
  cases compared to fresh resolved pixels. Also test changed entity alone,
  undersized book and mixed direct/in-view placement.
* C11 camera_pixels 121–165 inclusive (commands): all 45 changed non-holds
  refused by all three. Exactly the fresh 364,500 cells, 225 expansions
  and 48,799 segments **plus** 225 consumer encodings, 30,825 input bytes,
  225 group hashes and 1,170 comparisons. Cold also costs 364,500 cells
  and 47,767 segments. This is a loss, not a free fallback.
* C11 physics 612–629 inclusive (pixels): 18/18 local for all three.
  10,016 / 145,800 cells, 443 clears, 523 / 1,706 expansions, 299,543 /
  413,341 segments. No old or full current snapshot on consumer revision;
  1,706 encodings (200,854 bytes), 1,706 group hashes, 150,044 subset bytes.
  Auto additionally needs the 301,588-byte current projection instead of
  direct encoding; prior needs that and 304,436 old bytes. Seed costs
  145,800 cells, 416,410 segments, 304,436 full bytes and for the consumer
  1,716 encodings (202,044 bytes), 1,716 group hashes and 63,720 retained
  bytes. The 18-position book has a different per-position budget share
  from the whole shot.

### Reproduction

Build only `pq-description` with [the private CMake include](README.md).
Use `--controls` for regression checks and `--cases` for the eight pair rows.
Stage the [exact packages](description_inputs.tsv) and C11 key arrays
as in [the book protocol](book.md). The SDK refresh changed both package
hashes for flask, tetrahedron, row_swap and projectile; **no previous
totals are used as comparisons**. All four alternatives run together on
the refreshed inputs. For example, with a private runtime `r`:

```sh
exe=build/release/bin/pq-description
"$exe" 1080 commands 0 0 "$r/input/$name.pldn" "$r/edits/$name-edit.pldn" > "$r/fd-$name.log"
# Current producer (6bf4d6202 and later). For the dense-grid data in this
# study use the archived c64ae70fc executable and omit --direct.
python3 -I perf/c11/pq_incremental/description_totals.py "$r" fd "$name" --direct
```

Require exit zero before reduction. For the controls use `commands 121 45`
and `pixels 612 18` with corresponding `--first` and `--count` on reduction.
The reducer checks both package hashes against the C11 pair metadata,
both passes in order, frame identity across all four variants, holds,
capacity, dense fallback, projection and subset charges. To join external
measurements, `--positions NEW.csv.gz` exports all consumer revision
positions with both key domains. A zero on an unchanged entry is not a
claim that the consumer can supply the picture without storage.

### Full replay with real workers

[Counts by shot, pass and alternative](description.tsv). C11 supplied the
refreshed 16 development pairs and key streams. Every projected key matched
both supplied streams; no extra IR-only hits among these 16. All raw programs
ran at 14b4f48f0 in commands mode. Cold: 21,407 positions including 6,919
holds. 117,352,800 cells and 170,278,458 segments on **every** alternative,
301,285,176 full bridge bytes on non-holds. The consumer additionally
inspects and encodes 1,744,851 records (176,484,861 hash-input bytes),
hashes 668,677 groups and walks 130,229,899 expanded points for support.
Auto instead pays the same number of group hashes plus 1,744,851
canonical draw hashes and 14,488 proof section scans. All slots fit. Peak
sidecar 4,163,640 bytes for both; sum of used bytes across 16 shots
30,218,532 vs 7,835,684 for prior. Largest consumer pointer vector 17,736 bytes.

10,081 same-position hits and 3,002 adjacent holds leave 8,324 probes.
The consumer and auto agree in every shot on work selected: 8,128 local
(including 680 full preparations), two same, 47 all-changed and 147
all-selected refusals. 28,758 clears. **5,377,891 / 67,424,400 cells**
(92.0% fewer), 150,683 / 957,244 expansions, 37,999,141 / 105,713,127
segments. Including cold once: 122,730,691 / 184,777,200 cells (33.6%
fewer). CPU headers are still 67,408,200 on revision. Prior emits 4,960,878
cells with 131,687 expansions and 36,561,025 segments, but regenerates
8,324 old descriptions and 182,908,056 old bridge bytes.

The consumer does not regenerate any old input. Only 6,956,428 full current
bytes on refusal instead of 182,993,356. Adding the same 82,961,016 subset
bytes to each witness arm gives 89,917,444 vs 265,954,372 bytes projected.
The consumer replaces 957,244 canonical draw hashes and 8,324 proof section
scans with 957,244 encodings (96,717,314 hash-input bytes); both still
hash 408,855 groups, do 675,156 comparisons and 11,104,742 row probes.
Do not turn byte or call counts into time: group hash inputs are longer
on the consumer, source retrieval isn't measured, and the common front
end still has to describe the frames.

### External camera variant and limits

After freezing the comparison, C11 supplied a **separate edit** on
linearity, terminal width .15 to .1501 at the same centre (zoom rows).
2,394 positions, 1,843 N1 unchanged and 289 adjacent holds. 262 probes.
Four more positions (495, 496, 500, 1044) have equal projected IR keys;
the consumer also proves them same. Four local hits (14 cells each) and
254 all-changed misses. All variants with proof write 2,057,456 cells.
Fresh writes 2,122,200 after N1 hits, but the fairer baseline after also
crediting every IR-only hit is **2,089,800**, 4,235 draws and 1,306,518
segments. The consumer still expands 4,191 and builds 1,306,342 segments.
It encodes 4,299 records (612,137 bytes) and does 53,005 comparisons for
very little saved work. No claim the misses reflect actual pixel changes.

A [counterfactual](description_skip.py) on the same audited logs used
F's two-miss / 16-position cooldown, here triggered only by all-changed
failures. Same-position hits reset it, adjacent holds do not spend it.
Run with runtime and the shot names. On camera_pixels it avoids 39 probes
(195 encodings, 26,715 bytes) without losing any local hits. No other
original shot triggers. On zoom it avoids 224 probes (3,679 encodings,
523,857 bytes), but sacrifices one of the four local hits, adding 8,086
cells. **Do not enable it** just to improve a proof-work counter.

Independent review exposed an over-strict verifier: a two-position colour
hold can alias an earlier entity and then participate in a distant local
edit. The regression failed at tile 3615 with the old ID comparison.
The colour verifier now checks the requested colour and sample alphas,
not entity IDs. The explicit pick refusal is unchanged. A second control
changes a binary64 header while keeping the projected IR identical.
Both pass. Neither change alters admissions or the raw counts above;
the original full sweep passed even with the stronger ID comparison.
