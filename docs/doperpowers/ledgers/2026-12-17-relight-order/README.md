# Keep the order of a mesh relight without keeping its winners

**Keep a light-independent order and choose the winning colour at
replay.** A forward stream gave the same packed samples with almost
no duplicated shading on the modeled poses. Its biggest cost is
building that representation *beside* the captured one. A comparison
must include capture and publication, not just a warm pass.

Private [CPU probe](order.cpp) and [Linux results](observed.txt)
at a6356ba25. In an authorized checkout:
`bash docs/doperpowers/ledgers/2026-12-17-relight-order/run.sh`.
The starting point is the d8f20726a retained-relight experiment,
not #490's general renderer. This study requires **unchanged
visibility**. No moving camera or changing material admissions.

## Results

All three edit states matched the fresh order and independent packed
streams. The 1080p test covered 3,642,984 nonempty pixel-edits. The
poses had no same-depth/same-key ties; those were tested separately.
The synthetic late winner changed packed output when frozen. A
two-hit inversion refused two slots and succeeded in three; the
4096-hit stress used **8,186** operations. A 4097th hit refused.

| pose | hits | lane references | extra masked operations | pixels split | longest list |
|---|---:|---:|---:|---:|---:|
| 320 f0 | 217,171 | 314,077 | 23 | 23 | 38 |
| 320 f51 | 236,698 | 323,159 | 10 | 10 | 47 |
| 1920 f0 | 4,748,874 | 11,304,520 | 1,942 | 1,728 | 34 |

Fixed-light payload in decimal MB. Only the masked path here
does not materialize current half4s. The peak column is a lower
bound on concurrently live capture + masked program.

| pose | raw | colours | independent | masked | peak |
|---|---:|---:|---:|---:|---:|
| 320 f0 | 8.28 | 1.74 | 5.70 | 4.80 | 13.08 |
| 320 f51 | 8.98 | 1.89 | 6.12 | 5.19 | 14.18 |
| 1920 f0 | 187.55 | 37.99 | 143.90 | 111.61 | 299.15 |

At 1080p, the compiler performed 11.30M depth evaluations, 13.16M
ordering comparisons, and 30.01M lane tests at 7.50M candidate heads.
The fresh replay control performed 33.91M depth evaluations and
39.47M comparisons over three edits. Every arm still needed the same
33.91M layer folds. These are CPU comparison counts on covered keys,
not #490 bitonic instruction counts. Masked vs independent traversal
slots were 7.09M vs 11.57M at 1080p, but 372,992 vs 370,304 at 320
f51. Nothing here settles the cost of four live accumulators or the
number of edits required to repay capture.

## What is precomputed

In the native experiment, a pixel retains a head and count and each
hit retains a link, three depth words, a tag and either four lighting
factors or six shading inputs. A light edit shades once per hit into
a fresh packed half4 array, then does the four per-lane ordered folds,
including sorting again. A colour edit can change which of two
coincident fragments wins. It cannot change which contenders have
the same key and depth.

* On capture, sort the covered subset of each lane by reversed depth
  and draw. All subelements here are zero. Give each tied class a
  deterministic order *within this capture* by hit index, independent
  of colour. Set one bit to end each class. No equality inferred from
  proximity or from a draw ID alone. In a device attempt compute these
  keys at the same compiled depth site as fresh or prove that choice
  equivalent: a contracted addition can change a class boundary.
* **Independent streams.** Store one 16-bit reference per covered
  hit/lane, 12-bit pixel-local hit ordinal (4096 allowed) plus end
  bit. Keep packed colours computed once per hit in a separate replay
  dispatch. The price includes two offset words per pixel and, for
  nonempty pixels, four 16-bit lane lengths, then references packed
  two per word with per-pixel tail padding. Four independent owners
  do not sort. A baseline duplicating the factor for every covered
  lane skips the colour array but shades once per reference; the
  printed size for that alternative is an optimistic floor without
  extra lane directories.
* **One masked stream.** At most four distinct candidates sit at
  the heads of those sequences. Emit the first whose remaining lanes
  are all ready, or if none is ready emit the candidate with the most
  ready lanes, for those lanes only. Each operation consumes at least
  one reference. At most 4n for n hits, and n if no split. This is
  not an optimal packing proof. Copy the actual factor and replace
  the old depth and link fields by nothing. Its tag holds the current
  lane mask and the subset that closes a tie class. No packed colour
  pool needed: one thread owns four accumulators and up to four
  unfinished maxima, shading one operation at a time.
* For **either** representation, within a class take the current
  lexicographically largest packed (BA, RG), then composite once.
  Even the non-winning members must be relit on the next edit. Taking
  a lane's subsequence reproduces its original depth/key sequence by
  construction. This preserves the exact order of all *adds* without
  relying on associativity. The frontmost positive stored alpha still
  supplies the opening draw; any entity mapping must be current.

## Checks and what is priced

The [shallow geometry fixture](../2026-12-17-shallow/README.md)
on individual W-3d poses, treating **all** 13 mesh draws as
translucent, including the ground; no opaque record, card or overlay.
The fixture uses its own projection, fixed sample rules and two-sided
triangles. It is not native hit data. The factor vectors are diagnostic
dyadic values driven by face ID, **not** GGX from the benchmark.
Evaluate base plus (response × light) × cosine before multiplying by
fixed draw alpha and packing. Use the hash-pinned Tier 1 CPU encoder.
Compare three fresh lighting states including a change in light colour.
The oracle rebuilds the covered subset on each edit, re-evaluates
depth and sorts by the full depth/draw/BA/RG order before dropping
duplicates. Compare scene sum, weight, transmittance, layer count,
front draw and four packed sample words for every nonempty pixel.
No colour-management, full render, cache-hit validation or native
FP equivalence claim.

Force a colour-dependent winner flip, two overlapping planes whose
order differs by lane (two operations cannot encode it), an equality
only at one sample, a 4096-hit case and a 4097 refusal. A partial
program on capacity failure is never replayed. Keep the fresh sort
or retry from a complete capture; never truncate to an estimate. The
original raw count, not program length, drives the 4096 limit. Bound
all new loops, address arithmetic, generation and retry separately.
All original relight invalidators still apply. For fixed-direction
factors this includes a direction change; the keys cannot extend to
light-dependent coverage, deformation or secondary transport.

Reported bytes are **logical** at exact occupancy, neither forecasts
nor physical reservations. Raw or compiled head/directory 8 B per
pixel. Original factor/geometry stride 36/44 B; compiled 20/28 B,
plus the alternative reference representation where indicated. The
geometry stride is a projection, not a second shading simulation.
`peakRawPlusMasked` shows concurrent raw inputs and final output alone;
it omits sorting scratch, the working lane sequences, counters, queues,
argument buffers and the picture. Reservation without knowing the
split count needs an upper limit or an extra sizing pass. A capture
still rasterizes and must gather, sort, compile, write, synchronize
and publish before any savings can recur.

`issue32` is a traversal proxy. Take the maximum loop length within
each row-major set of 32 pixels for the masked arm, or eight pixels
× four sample lanes for independent streams. Charge 32 times that
maximum even for idle threads. The operations do different things:
the former includes shading and up to four folds, the latter one
contender visit and a separate flat shading pass. No bound on shader
register usage, GPU occupancy or time follows.
