# Which FFV1 checks can a later publication inherit?

Private same-process experiment, not a change to publication policy.
The [strict assembly](2026-12-17-ffv1-delivery.md) already reads the
entire old file and the entire closed candidate once each. Keep both.
The expensive work left at verification is two decodes, repacks and
SHA-256s for each output position. A local revision with lots of retained
pixels can still need two whole-movie decodes.

## What can be transferred

Treat the verifier as a deterministic function of an **exact decoder
invocation**, not of a file path or a list of affected rectangles. A cold
file that passed both checks established two facts:

* The whole ordered input, from a new decoder through flush, produced
  exactly the ordered expected tight frame hashes.
* Each part's input, from another new decoder through flush, produced
  the corresponding expected hashes independent of previous parts.

The first fact can transfer to **the same whole ordered decoder input**.
It cannot be cut at will. A reset after each key is what the codec
promises, but a history-sensitive decoder error is one reason for the
two checks. A clean suffix after a changed input cannot discharge that
check by pointing to a key flag. The second fact is compositional: an
unchanged independent invocation has the same evidence without any
assumption about the previous part. Identical raw holds alone or some
identical slice bytes within a packet do not establish equality of
either invocation.

This uses the same collision-resistance assumption as the original
SHA-256 packet and picture checks, plus deterministic isolated decoding
in **the same process with the same loaded verifier**. No certificate
is accepted from a file, producer metadata, caller-supplied checksum
list or another job. This does not prove the absence of an intermittent
hardware fault, data race or nondeterministic decoder. If the requirement
is to physically rerun both decoders every time (including to probe such
faults), reuse is not equivalent and must stay off.

## Experiment

`cpp/media/tests/delivery/verify.{c,py}`. Only the fixed single-video
1920×1080, FFV1 level 3 CRC Rice, 30 Hz, 1 ms, cut 6 fixture under the
locked single-thread CPU decoder. Independently check demuxed track,
clock, key/packet flags and supported metadata. Refuse side data. To
avoid accidentally treating an uncommitted stream option as irrelevant,
construct decoder parameters solely from this fixed domain, layout,
colour tags and exact codec-private bytes. Ignore container offsets;
normalize packet duration and time base after validation. Compare with
the original decoder path separately. This specialization cannot be
silently applied to other formats or streams.

A trusted in-memory seal holds the verified file SHA-256, profile hash
and one 32-byte commitment per part. Each commitment binds:

* verifier domain, layout and codec profile, start index and true length;
* in order, one SHA-256 of the full payload **and** the corresponding
  independent expected tight digest per position.

The start and length determine the validated canonical PTS, flags and
flush boundary. Positions are not interchangeable. A 13-position file
uses 160 bytes of digest fields, including 96 for parts, before object
overhead. A 2,909-position collection split as in the three measured
films needs 485 part digests (15,520 bytes) plus three 64-byte pairs.
These are not pixel caches. The ordinary raw oracle and write/read
hashing still cost work. The probe also holds a writer and reader
commitment list while comparing; no constant-space claim.

At write time build the proposed list from the actual joined packets
and expected tight hashes. The input source still has to pass the full
file digest before its seal is usable. After close, predict equality
part by part **before** the first packet of each part. On the normal
forward demux, rebuild every commitment; compare the actual one before
accepting the part. Never publish before the last comparison, EOF,
drains and file closes. A lying prediction, inconsistent truth or other
late error fails the private attempt; there is no uncharged retry.

On a whole-stream match no new decoder is needed under the same-process
assumption above. Otherwise run the continuous decoder from zero to
the end. For exact hits omit only the independent reset decoder. For
misses retain both decoders but compare all active bytes of the second
image with the first at their respective row strides. BGRA→RGBA and
planar 4:2:0→NV12 are bijective byte permutations on these layouts, so
byte equality proves equal tight bytes including alpha and both chroma
planes. Hash the first tight result against independent truth once.
This trades a second repack and SHA for reading both native outputs,
a comparison and concurrent live frame references. It is not a general
rule for colour conversion, range mapping or subsampling.

A missing trusted record must not authorize a skip. A verifier upgrade,
profile mismatch, unsupported packet metadata or noncanonical stream
needs a full compatible verifier or refusal. A bad source identity or
unknown output payload is an integrity failure, not an invitation to
declare a cache miss and trust it. A changed partial history invalidates
its **entire** independent invocation. There is no current receipt for
the behavior of the stock decoder on a novel mixture of slices.

## Work bound on the three-shot revisions

Using only the independently observed cut counts at
`7d5ae66b8:cpp/media/tests/sparse/GRIDS.md`: 2,909 positions, 1,793
in affected parts. If all and only the other 1,116 certify and each
shot changes, the model goes from 5,818 decoder positions to 4,702,
including 2,909 uninterrupted. Tight hashes fall from 5,818 to 2,909;
1,793 native frame comparisons remain. All compressed reads and the
old-file check remain. This is **not** an observed hit rate, timing or
a reduction in rendering. The 18-position physics witness changes all
three parts, so it predicts zero reset skips under that assumption.

## Moving work before close

The independent check has a second use: take the encoder's outgoing
packets as a proposed canonical stream, decode **that** stream while
writing it and require an exact commitment match from the **closed**
demux. This is a structural way to remove decoder work from the close
tail, not a claim of less total work. In the separate `check_emit` arm:

* Start a continuous decoder on the first outgoing packet. On marked
  parts also start a new part decoder. Feed the actual packet that
  will be handed to the mux, before the mux sees it. Use the paired
  native comparison. An empty plan may predict a reset hit, but the
  outgoing part commitment must equal the corresponding trusted one.
* Flush both, require the complete old file digest, the writer's
  trailer, I/O and closes. At this point the checked invocation is
  known; there is **no** verified new file identity yet.
* Read the entire candidate, validate and canonicalize, compare each
  closed commitment to the checked stream and obtain the new whole
  file digest. A final-packet change fails before publication even
  when every planning decision was correct. The original full decoder
  remains a separate control, not a prerequisite of this proposed arm.

Fresh truth must already be available for the corresponding output
position. If it comes from a later independent render, this arm cannot
compare it early without deferring the decision. An early verifier
also competes for CPU and must overlap codec memory, the application
and output queues. Under the single-process probe there is no parallel
execution. In a future overlapping design, keep packet ownership until
both mux and verifier release it. Charge backlog, producer stalls and
the last unfinished verifier work through publication.
