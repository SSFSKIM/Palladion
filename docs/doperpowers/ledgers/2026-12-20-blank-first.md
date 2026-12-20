# Blank at the first export: supply a colour, not an old movie

**First compare a resident BGRA canvas with a sparse encoder fed by
one background history.** Both can receive the same compact stream.
The former is a strong control even if no FFV1 relocation works.
The latter can avoid encoding repeated blank regions, but cannot
omit slices from the file. Neither optimization is a switch on a
dense rawvideo pipe. Private source/archived arithmetic, not a run.

**[Actual mask pricing](#what-the-15-archived-masks-change):** the
first export has enough empty histories to justify the explicit
450/G6 comparison. Charge 44,568,576 codec input bytes including
cold calibration. Prefer a 3,898,908 B page handoff to **either**
encoder, rather than transmitting entire selected slices.

## Pin the output, not the word “empty”

`33dec334b:cpp/render/regions/tests/grid_test.cpp:49–88,115–119,149–181`:
15 outputs, each eight consecutive W-math archive positions from
`5197ba019:spikes/s1/data/W-math.pdl`, 1920×1080. Use 60/1 for the
diagnostic file, not as a claim about authored time. No 3D. Constant
linear background (2⁻¹⁰, 1/8, 1/4). Eight zero records form one run;
the sums and division by eight are exact here. The sRGB branches
and nearest-code rule give **RGBA (3,99,137,255)**, so write **BGRA
(137,99,3,255)** to the codec. Check against `finish({},0,bg)` in
the actual consumer. The capture's original background, transparent
black, and the FFV1 calibration's all-zero bytes are all wrong seeds.

Use presence of **any** command across all eight matching prepared
positions. Include held ink. An absent command under this producer
proves zero, not vice versa. Do not infer absence from a missing strip
on a product hit, equality to opening, endpoint agreement, a zero
alpha test or an unused cache slot. Treat an unknown source as full
or refuse; keep exact timing, half-word equality, ordered composition
and opening IDs independent. A varying backdrop, dither, filter or
other downstream dependence requires proof for the **finished**
packed bytes, not just a zero overlay. No reuse across changed
settings, renderer, or an unapproved numerical path.

## Move less, even with a dense encoder

Use 30 × 135 bits for the union of occupied **64×8** pairs, including
both halves. Send only marked blocks, scan order, 2,048 B each.
The narrower 8×8 span test sends 256 B per mark. Marked payload
includes all its pixels, even ones resolving to the background.
A directory and binding to the ordered source/plan travel separately.

`1e7157b9c:perf/c11/pq_incremental/mixed.{cpp,tsv}`, first 15 rows,
columns 6/7, backed by the CPU strip archive, **not observed terminal
transfers**. Wide marks all eight 8×8 blocks per pair. Span uses
the union of actual command X ranges. For the 450 grid either marks
exactly the same 64×72 slices: no nonempty header without a span
and neither block straddles a slice boundary. This does not hold
for an arbitrary grid.

| Output positions | Wide payload B | Span payload B |
|---|---:|---:|
| 0–5 | 4,646,912 | 1,714,688 |
| 6–11 | 4,651,008 | 1,718,784 |
| 12–14 | 2,621,440 | 984,064 |
| All | 11,919,360 | 4,417,536 |

Totals = 46,560 and 17,256 marked 8×8 equivalents × 256 vs
124,416,000 dense B. Row-aligned wide masks take 135 u32 per output
(8,100 B total); tight span masks 4,050 B each (60,750 B total).
Charge building/reading masks, gathering, holds and completion. A
6-frame sparse buffer for discovering the cut union can use at most
4,651,008 payload B here under wide, not 49,766,400; don't retain
the eight dense Y5 planes to do so. If all upstream masks are known
early, process in order without buffering these six pictures.

Strong non-relocating control: open a full-size libavcodec context.
Initialize **one writable** BGRA frame once. At t write current
marked blocks directly in BGRA, and restore background in previous
support minus current. Nothing else is dirty by induction. Use the
actual previous contents of **this allocation**, not the last
submitted frame if the slot rotates. Never write while referenced;
check writability after draining, charge any copy, new allocation,
init, alternative slot tracking or stall. With one reusable slot:

    logical writes = 8,294,400 + Σ |S_t| + Σ |S_(t−1) minus S_t|

In bytes. Ignoring overlap gives an upper estimate of **31,223,808**
wide or **16,792,320** span, including initial fill (last outputs
909,312 / 337,152 B). Still submit and encode all 124,416,000 active
bytes. No full RGBA intermediate, full pipe, prior movie or special
FFV1 profile required. Sending blank rows via scatter/gather to the
unchanged rawvideo CLI would still send every byte. If the full frame
already exists, also retain a direct dense handoff without any masks.

## Encode less: a virtual background donor for the first cut

The existing `72145307a:cpp/media/tests/sparse/lag.c:274–307` **requires**
a dense first cut. Do not lie about a lag or remove its provenance
check. Instead give `packet_bank.c:272–400` six in-memory template
packets for a different, explicit profile: 30×15 equal slices, BGRA
FFV1 v3 Rice, CRC, GOP 6. No prior render, seed file or stored pixel
cache. Four distinct things have to be supplied:

1. **Full track.** Open the actual full encoder for matching global
   parameters and fallback (charge open/state). Preserve rate, colour
   fields, sample aspect and CodecPrivate. Do not mux small-track
   parameters. Keep the pinned build and thread settings.
2. **Destination prefixes.** The [profile receipt](2026-12-17-ffv1-profiles.txt)
   stores lengths and a hash, **not the bytes**. On a genuinely cold
   process with no profile asset, get a key and non-key full-grid
   packet from two constant **actual background** frames; split and
   validate all trailers. Keep them as immediate controls for the
   first two assembled template packets, with exact byte comparison.
   Use the BGRA 450 lengths, require SHA-256 of the concatenated
   ordinal prefixes (all key, then all non-key) to match
   `6e9b509f79a745fd03ecac0b3c488750ae2594cec73f9cbd00c9fc3fc9cd8f30`.
   Flush and close this calibration context; don't start a movie at
   its phase 2. This costs 16,588,800 input B, not six full encodes.
   A version-bound table generated once could retain ≤3,600 prefix
   bytes plus lengths, domain and validation, not six background
   pictures. Charge generation separately; it is not in this checkout.
3. **Residuals.** Encode one real 64×72 constant tile six times
   consecutively with the matching one-slice configuration. Pay
   110,592 input B. Check key bits, two-byte source prefix, length,
   status and CRC. For each phase and destination replace just the
   prefix, retain that phase's residual, regenerate 24-bit length,
   zero status and CRC. Validate all 2,700 fragments. Cache the six
   complete immutable packets, **not** six copies of the first
   packet. Use phases 0…5 again only after reset; last cut takes
   0…2. Even an entirely empty picture needs a valid full packet.
4. **Live histories.** For each cut OR the 450-bit masks including all
   exposure inputs. An active ordinal at even one position belongs
   to the full cut **from its key**. Fill unmarked blocks locally
   with the exact background, including active ordinals before first
   ink and after last ink. Do not use the transparent-black padding
   helper for a real position. Group sorted IDs in 16/4/1 histories,
   same order through the cut, send 18 complete 64×4 cells per active
   slice per phase to the bank. Join against the **unchanged** template
   at that phase, never against the previous joined picture. Finish
   the short cut without extra frames. Use separate admission and
   memory budgets: the earlier 79-wide occupancy was a test case;
   the bounded constructor accepts only 225, not 450.

Keep compact transport outside the bank, not a second full strip
download. At 450, for unpadded bank widths a,b,c, let
K = 6a + 6b + 3c and g(x) = floor(x/16) + floor((x mod 16)/4) + x mod 4.
One pass needs 18,432K input B and 6g(a)+6g(b)+3g(c) group calls,
plus calibration and representative. With two full calibrations,
break even on **codec input only** at K = 5,844 of 6,750. With an
already calibrated table the threshold is 6,744. Both still pay
for 6,750 published slices, packet copies, CRC work, codec context
memory, mux and all verification. High occupancy can lose well before
that break-even. Fall back dense before a cut on profile, capacity
or proof refusal; discard a failed partially advanced attempt.

Don't infer K from total ink. The widest single exposures in the
three cuts occupy 398, 400, 444 wide pairs. Each history contains
nine pairs, so a,b,c ≥ 45,45,50 (K ≥ 690); aggregated counts don't
supply the union. A 64×4 header at (column x, strip row y) maps to
`30*(y/18)+x` using integer division. Keep a bit even if the position
will later use a held lookup. A single missing stroke in phase 5 is
enough to invalidate the entire clean-history assumption.

## What the 15 archived masks change

Source arithmetic from `3d7c72355:docs/doperpowers/ledgers/2026-12-20-compact-grid.{history,counts}`
on the CPU producer at `a213d1239`. These are actual **input support**
observations. The upstream lead reports that the pinned FFmpeg 9.1
CLI encoded the dense compact-fold RGBA as **816,679 B** and the
decoded 124,416,000 B matched fresh (channel d0905098:305). Those
two archive files contain masks and counts, **not** that MKV, its
prefixes or the CLI packet walk. The sparse comparison at
`bfd2d63da` has not run.

Read each bit string from the right in groups of 30. Outside slice
rows 9…11 the same 85 positions are marked on every output (this
does **not** mean equal pixels). In rows 9,10,11 respectively the
three cut unions have 4+5+5, 4+5+6 and 6+7+8 positions. This gives:

| Outputs | Occupied per output | H | OR width | Live K | Background fills K−H | Group calls |
|---|---|---:|---:|---:|---:|---:|
| 0–5 | 95,95,93,93,94,94 | 564 | 99 | 594 | 30 | 54 |
| 6–11 | 95,95,96,97,100,100 | 583 | 100 | 600 | 17 | 42 |
| 12–14 | 102,104,106 | 312 | 106 | 318 | 6 | 30 |
| All | | 1,459 | | 1,512 | 53 | 126 |

The first cut is a useful negative against counting only the largest
individual frame: it needs 99, not 95. Even in this slowly growing
support there are **five disappearances** (two entering output 1,
two at 2, one at 4). Forgetting those clears on the resident canvas
is unsafe; a marked slot need not contain visible ink.

* At `bfd2d63da` each arm would request **26,892,288 B** from
  `grid.rgba`, 105,048 reads if each 256-byte request completes.
  A direct in-process producer would not do those syscalls. One-slot
  canvas writes 35,278,848 B to the frame before any copy-on-write.
  The bank adds 976,896 B of local fills to the 26,892,288 B, peak
  strip 1,953,792 B. Its lazy cover ends with six 16s, two 4s and
  three singletons resident (107 slice states, not a memory bound).
* **5,238 of 6,750** output fragments can come from the template.
  With two calibration pictures and six miniature representatives,
  codec input drops 64.18% vs dense. If counting active bytes through
  the two required closed decodes as well, 373,248,000 becomes
  293,400,576 B (21.39% reduction in this work proxy). There is no
  evidence for a corresponding time or file-size reduction. Keep
  the real CLI file-size comparator; more headers can cost more
  even with many fewer newly encoded pixels.
* **Why check the actual CLI geometry first:** if it were a 5-column
  × 4-row grid with 12-frame resets, projecting these 64×72 masks
  conservatively gives 3,4,4,5 occupied columns in the four bands
  **on every picture**. Row 7 straddles y=540; count both bands.
  Even granting identical relocation mechanics, 240 live + 40
  calibration + 12 representative slice inputs out of 300 leaves
  only **2.67%** saved before extra work. Reject that cold route on
  this mapping. This is conditional: neither that geometry nor the
  finer header coverage at its boundaries is in the receipt.

### The actual fold already knows smaller output pages

At `a213d1239:cpp/render/regions/tests/grid_test.cpp:101–105,121–136,201–231`,
`skip` is uniform across **8×4**: the lookup is one occupancy bit
and held is uniform over the enclosing 8×8. For these fully prepared
groups, OR the low eight bits of all eight post-prune address entries
at each 64×4 site. Held later bits were explicitly cleared, so this
is exactly the set on which the gather loads at least one record.
Equivalently, initialize a byte per site, OR in each producer's
final bits as it emits them and avoid a separate directory traversal.
If a demanded input has no directory, it is **dense**, not zero:
set the bits for the relevant readers. No external/absent-input
generalization from the archive.

Subtract the `.counts` blank fields from 2,073,600 per frame:
367,776 + 366,784 + 209,792 = **944,352** non-skipped pixels.
Send the complete RGBA8 of 29,511 marked pages in strip/bit order,
128 B each, plus 8,100 directory bytes per frame. This is
**3,777,408 + 121,500 = 3,898,908 B** before framing and binding.
The directory permits an exact prefix count and one sequential
scatter. A missing page means the packed background; on the canvas
restore it if previously marked, on the bank fill the corresponding
four 32-byte spans locally. With one slot, no COW and no overlap
credit, canvas writes at most 8,294,400 + 2 × 3,777,408 − 287,232
= **15,561,984 B**. Charge the producer's mask construction and new
output writes, not another resolve. Still preserve required linear
output and picks.

This estimates a handoff; the CPU trial actually wrote full frames.
The exact post-prune **positions** are not archived. Keep the
unpruned K price above until checking the page payload and any
tighter OR against full fresh outputs. There is no evidence for
skipping further history encodes from the blank count alone.

## Evidence and rejection

* `031a4e7c0:cpp/media/tests/delivery/profiles.py:112–146` actually
  relocated one **all-zero** history to all 450 ordinals × six phases
  against full slices, plus separate moving controls. The zero seed
  was 149,066 B including container, not a size estimate for this
  colour. [Grouped controls](2026-12-17-ffv1-grid.md) and the
  [60 Hz clock](2026-12-17-ffv1-rates.md) are separate evidence.
  The earlier [dictionary rejection](2026-12-17-ffv1-lag.md) was a
  moving physics excerpt requiring equality discovery; not this
  cheap positive blank certificate. None tested a nonblack virtual
  donor against these packed pictures.
* Keep the actual pinned CLI `-threads 1 -level 3 -pix_fmt bgra`
  without silently adding `-g`, `-slices`, `-coder`, or `-slicecrc`.
  The [1080p default observation](2026-12-17-ffv1-grid.md) of 20
  slices / GOP 12 came from **libavcodec**, not this CLI. Even if
  repeated, a different reset interval, unknown coordinate boundaries,
  prefixes, coder and flags do not license the 450/G6 template.
  Inspect actual packets and CodecPrivate. A successful dense
  CLI comparison with forced grid/GOP (`8ef988915:cpp/media/tests/sparse/flight.cpp:237–244`)
  is also not the default. If unchanged stock packet identity is
  required, reject the proposed sparse profile unless proven identical.
  If independent lossless delivery is sufficient, compare the same
  final pixels, duration, tags, access, **file bytes and complete
  time** across profiles, with no default change.
* Separately require exact full-sized fresh **same-profile** payloads
  for the proposed arm, input RGBA including alpha, continuous and
  independent reset decodes, profile, clock and complete closed read.
  Absolute 60 Hz keys at 0,100,200 ms, last PTS 233, end 250. Hashing
  reconstructed row spans and repeated background still hashes
  124,416,000 B; two full verifications alone decode 248,832,000 B.
  Do not count the dense fresh oracle as free evidence on the live
  path or the diagnostic's extra encodes as a measured saving.
  Challenge the held coloured prefix, late blink, disappearance, blank
  tail, stale mask, swapped coordinates with valid CRC and changed
  background. Verify the exact ordered output against the independent
  full fold; a perfectly checked encoding can preserve a wrong fold.

## File-only test of the assumption

[blank_first.c](../../../cpp/media/tests/delivery/blank_first.c)
is a single private Linux TU for the optional export from
`a213d1239:cpp/render/regions/tests/grid_test.cpp:341–392`.
**Not compiled or run.** For a future authorized CPU lane use the
same C11 pinned FFmpeg [build recipe](2026-12-20-orbit-exterior.md#closed-file-result),
substituting this TU. In a new empty private scratch directory:

    blank_first history.txt grid.rgba fresh.rgba [stock.mkv]

Use absolute paths outside scratch, trusted immutable inputs from one
successful export. Supply **only** the 15 LF-terminated
`history=i hot=...` lines, i=0…14, preserving leading zeros.
`std::bitset` puts ordinal 449 on the **left**. These masks came from
the unpruned *reference* headers in this diagnostic. A real crossover
needs the same bits from the current producer **before** discarding
held pages. It cannot charge that reference pass to somebody else.
The files are tight little-endian packed RGBA, no padding. Supply the
unaltered CLI output if available, not a re-encode of a candidate.

Both candidates deliberately use only the **coarser 450-bit records**
that actually exist. Each reads 72 × 256 B by offset per marked
slice-position in `grid.rgba`, never a pixel of a certified empty
slice. Count short reads and failed attempts; not a model of disk
transactions. At H hot slice-positions both request 18,432H B;
bank replay fills 18,432(K−H) B locally. This is **not** the 4.42 MB
span handoff above. The upstream test still materializes two whole
124,416,000 B streams; no GPU transfer saving in this diagnostic.

* First write `sparse.mkv`. Derive the track from the calibration
  encoder, free it before opening the representative, and never feed
  any prior file into the bank. `blank.mkv` separately exercises all
  templates, including fragments replaced in the real arm. Require
  both closed decodes to get the exact background everywhere **and**
  refuse this otherwise valid file against the real math truth.
* Next `canvas.mkv` uses the very same hot blocks, one writable frame
  and write/restore counts including any copy-on-write. Only then
  open `fresh.rgba` and encode `dense.mkv`, hashing the independent
  RGBA rows before swizzling. Require both candidates to match all
  three cut commitments and ordered payloads after strict checks.
  All three use the explicit private grid. No timing, link, retry
  or fallback in this diagnostic. A failure leaves only scratch.
* The optional CLI read comes **last**, never a header or residual
  source. Observe flags, trailer walk (−1 means unsupported), profile
  and ordered payload equality, sizes and nominal rate. Require tight
  picture hashes continuously and from actual demuxed keys, all
  starts and the exact 250 ms end. This does not validate its tag
  policy, slice boundaries, cues, CLI invocation or encoder options.
  The private pass alone is **not** a CLI result.
