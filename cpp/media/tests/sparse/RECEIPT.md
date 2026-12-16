# Native lossless comparison: what the producer must supply

Use the C11 paired FFV1 contract at `57958c608:perf/c11/README.md`
and `lossless.py`. These are proposed measurement inputs for the real
loop, not a timer for the software Vulkan proof in SCREEN.md.

**One take, two independent job invocations.** Each arm gets its own
fresh output root, daemon and cache. Only its edit inherits its cold
job's retained state. Both clocks run from client launch to successful
return through publication: charge opening, planning, proof, capture,
failed attempts, retrieval, segment close, child exits, remux, metadata
commit and final file close. No work left for the next job. Keep
immutable outputs for independent fresh parity **after all takes**.
No teardown or review gap inside either clock. Retain the original
invocations and route for audit. The C11 observation stores first_ns
and wall_ns (edit), with files=[first,edit] in that order. Match the actual preset and
step count of each file to the case, not just a shared preset key.

Compare monolithic optimized redraw to closed-{6,12} (copy clean
parts, redraw rewritten spans), then selected-{6,12} to closed at the
same cut, changing only access to checked previous pictures and local
updates. Same immediate-repeat rule: require a staged predecessor.
After skipping a clean part, equal keys alone cannot supply bytes to
start the next span; pay for recovery or redraw. Never count copies as
encoded or decoded. Separate RGBA8 and NV12 cases, not competing
implementations of the same quality. An ordinary local refusal under
the selected policy still counts, including any attempted decoder
starts and opens even if they returned no frames. Changing policy
instead invalidates that arm.

Keep the producer work trace besides C11's per-file fields:

* Record both book.bytes() reservation and book.used(), plus seed
  keys, staged digests and backgrounds (32 + 32 + 16 bytes per
  position before capacity overhead). Charge transient workspace
  and outstanding holds separately. Do not sum independent peaks.
* Collect Rows and Charges per position, including refused work.
  An empty dirty set still needs a checked old image; only nonempty
  local results go to the assembler. A held position is not a fresh
  proof. An unchanged colour key is not evidence for a pick.
* Record disk input, tight decoded bytes, new readback including
  discarded attempts and pipe bytes separately. A pipe hold is still
  an encoded position. Count old input opens, including reopens, not
  remux reads. Keep process starts distinct from part opens.
* Check each version against the same fresh reference on that device:
  frame order, count, timestamps, extent, tags, explicit tight bytes
  including alpha and independent decodability of closed parts.
  In the software proof both native FFV1 decode hashes differed from
  their staging-layout counterparts; never substitute one for the
  other. Container hashes identify files, not picture parity.
