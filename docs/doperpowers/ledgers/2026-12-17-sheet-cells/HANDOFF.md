# Private comparison for the daemon's sheet sink

**Goal:** reduce cumulative CPU readback, with the same completed
sheet, render keys, frame-cache work and error semantics. Not a daemon
change or approval to change defaults. [Producer evidence](README.md)
at c1bc00a41; matched file-side costs at
`98a3c8744:docs/doperpowers/ledgers/2026-12-17-sheet-file.md`.
Those are separate synthetic CPU runs. The production references
below are at a1486a92d; its jobs.cpp is the probe's f42a5bbfc blob.

## First native comparison to make

Keep stock delivery and PNG assembly as the control. Add a selectable
last-CPU-consumer sink for **only** sheet frames which would otherwise
be downloaded solely for downscale. A minimal pair can be restricted
to cache disabled, no IDs, 8-bit final sRGB, 4× or 8× integral boxes.
Do not conflate this with enabling the file optimization. Extend to
the general exact boundaries below before claiming all sizes.

* `cpp/daemon/jobs/src/jobs.cpp:657–691`: keep spread, preset/aspect
  checks, 64-bit admission, gap colour 48 and ordered cell placement.
  Replace the sheet callback's unconditional `f.pixels()` **only on
  admitted frames**. A CPU cache hit already has the right source.
  An adjacent reuse can copy the last completed cell. Do not assume
  a nonadjacent repeated result has pixels. Key retained cells by
  exact render identity, output and cell extents and filter version;
  never publish a cell as a cached full frame.
* `cpp/render/delegate/src/delegate.cpp:304–376`: select after the
  frame source and full CPU requirements are known. An accepting
  writer can fetch *after* delivery. If a full read may be needed,
  call the existing shared fetch once and reduce on CPU. Under the
  N4 loop use the actual store decision, not a guess from the request:
  auto without costs does not store; always and never differ. If that
  decision is late, charge the full route. A CPU reader needs a full
  frame; a GPU-only reader needs the original live target, not an
  additional download. Do not suppress or invent a cache write.
* `cpp/render/frame/include/palladion/render/frame/frame.h:21–30`:
  borrow the final texture only after successful finish, before slot
  reuse, and declare reads and staging dependencies. A separate
  compute consumer of the original target isolates arithmetic from
  render changes. Require the same error and map-read gates as
  `src/frame.cpp:842–869`; a failed execution or map is a failure,
  not a format fallback. Drop superseded/cancelled cell work. Preserve
  full-resolution picks and frame target ownership. A clean cell
  does not authorize publication of the sheet by itself.
* Deliver top-left row-major RGB, 3×cw bytes per row, ch rows.
  For 480×270, 388,800 B including all rows, no filter or gap bytes.
  Stock sheet destination stride 5,820 B. Delivery's file-side reader
  can borrow one row at a time; if overlapping bands keep the mapping
  live through their final read. Keep caps, backend check, namespace
  and image/sidecar order. Include the full output's failure checks.

## Arithmetic and bounds

Point load the **encoded final** RGBA8Unorm (no sampler filtering
or sRGB decode), recover each RGB code by nearest integer; never
reduce linear colour or individual shutter samples. For axis S → D,
take R=min(S,D); box i spans [floor(i S/R), floor((i+1) S/R)).
For D>S expand the R results on CPU with floor(j R/D). This is
exactly stock's max(start+1,end): a downsample partitions the source;
every upsample interval is a singleton. The two partitions are
independent. Integer sum order is immaterial if no overflow. No
rounding until the final (sum+floor(n/2))/n per channel, n the area.
If using 32-bit boundary multiplies, prove their largest product or
use the quotient/remainder recurrence in cells.cpp. Do admission
arithmetic in u64, including staging bytes and dispatch limits.

The largest box has ceil(W/Rx) × ceil(H/Ry) samples. With the stock
bias, u32 is safe through 16,810,048. Retain stock for unproved sizes
and all other unsupported cases; hardening stock separately changes
a historical result, so don't bake it silently into one arm.
The probe handles four consecutive output pixels per packing owner
(three u32s; zero tail padding **only** at the end). Handle channel
order and the final partial word without overlapping writes. Do not
index arbitrary row starts as word-aligned.

## What the evidence does and does not buy

* Twelve distinct 1080p frames incur **cumulative** stock RGBA
  12×8,294,400 B, not a 99.53 MB allocation. A reusable stock read
  buffer, current tight CPU frame, in-flight slots and writer-held
  frames have different lifetimes. The stock RGB sheet alone is
  4,807,320 B. A compact transfer is 388,800 B per position, plus
  any separately required GPU buffer, mapped readback or host copy;
  report their actual overlap.
* Compare bytes **and** time through completed cell placement on a
  permitted native lane. Include the extra source texture read,
  packing, submission, waiting and map cost. Check every RGB byte
  against the same full-frame read on both backends separately from
  timing. Keep the stock sheet vector and PNG encoder in both arms
  and compare the final PNG and actual JSON. Include odd dimensions,
  a partial last word, enlargement,
  repeats, retries and hits. Demonstrate the full writer still gets
  identical bytes and a GPU-only reader still sees its original
  target. Neither CPU identity nor a byte ratio is native evidence.
* Keep reversible full RGB24→RGBA255 restoration separate. It
  potentially saves one byte per pixel when a writer must run,
  at the cost of an extra device read/pack and CPU expansion.
  It is **not** needed for the terminal-cell pair.

## Independent arithmetic hardening witness, not a hardware report

Stock `downscale` at jobs.cpp:631–636 uses u32. The first risky
source width is **26,779** with cw=8: a matching-aspect white
26,779×5,021 source and a one-cell SheetRequest give ch=1, x=2
spans [6694,10042), n=16,810,308. Sum 4,286,628,540 fits but adding
8,405,154 wraps. This is a derived boundary, not the separate 32,768
virtual test. For cw≥8 and W≤26,778, box width ≤3,348 and box height
≤ceil(1.5 W/8). At the top of this range ch=1 actually requires
H < 1.5 W/8, so H≤5,020; ch≥2 has H/ch < 1.25 W/8. The product is
at most 16,806,960. The CLI normally asks for cw=480.

jobs.cpp:164 uses `cpp/render/delegate/src/delegate.cpp:44–58,104–112`.
Metal's cap 16,384 rules this out. Vulkan uses the manifest's
max_image_dimension_2d (device_vk.cpp:1406), 4,096 only if missing.
The request also needs a compatible frame aspect and successful
allocation and rendering. No such device/request acceptance has
been established. A wider sum and rounding bias in stock can be
considered independently of the performance row.
