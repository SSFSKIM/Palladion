# Can an unchanged two-second sequence replace itself later in a changed shot?

**Keep the prefix comparison. Test one held sequence, not arbitrary
repeated motion.** There's a 360-input difference hiding between two
recap schedules with the **same** redraw count. The Noto archive
cannot answer whether their HEVC decodes agree. This is a source-level
fixture, **not run**. No MP4s or per-access-unit data in that archive.

## Inventory and a rejection already visible

Source pins and comparison contract in [revision close](2026-12-20-revision-close.md).
At `60a36a37b:perf/c11/`, the Noto recap package hashes in
`screen30/noto/recap.json` match `screen30/noto/inputs.json`, whose
key digests agree with `part-keys.json.gz` (original 150c6bfa…,
edit 979fa4c4…). The labels at 1113→1114 go 754→755 and 1060→1061;
each holds through 1438 inclusive. The versions differ throughout
[677,1439). Neither version's final key can supply the other.
All indices below are half-open except CLI ranges.

At the nominal 60-picture resets, **within each file**, [1140,1200)
has the same ordered input as [1200,1260), [1260,1320) and [1320,1380).
Position 1140 follows a different compression history than 1200.
From `screen30/noto/recap.frames.json.gz`, using
`quality.residual_delta_rms[0]` on identical staged inputs:

| Version | Y PSNR at both starts (dB) | Y change RMS into 1140 | Into 1200 | Into 1141 |
|---|---:|---:|---:|---:|
| Original | 52.74543 | 0.682901 | 0.347210 | 0.264549 |
| Edit | 52.70685 | 0.686167 | 0.345839 | 0.260548 |

Thus **reject transplanting the first temporal measurement** along
with an interval, even if the decoded pictures are identical. It
would overstate the original second join's squared change by about
3.87×. Compare to the actual predecessor, including 659→660 on the
revision. Freezing the decoded start instead of emitting the next
sample fails already at 1141. This is decoded change, not a visibility
judgment. Benchmark-audit independently reports matching PSNR triples,
peaks and peak locations across all repeated offsets in both versions
(channel c9038ca5:41); those summaries are many-to-one, not proof of
decoded identity. They do not certify a 59-picture prefix either.

## One encoder session per file, no 59-of-60 truncation

Make the 59-picture tail a real final input, behind the same number
of predecessors **modulo 60**. This uses the stock arbitrary frame
list (`cpp/daemon/jobs/src/jobs.cpp:287–301`), **not** a change to the
encoder API. Session-local ordinal zero is the first selected position.
Repeated groups cost a full set of destination samples and bytes.

| Stock inputs selected (inclusive) | Count | Key runs | Role |
|---|---:|---:|---|
| First, all | 1,439 | 776 | cold and prefix donor |
| Edit, all | 1,439 | 776 | cold |
| Edit, 660-1438 | 779 | 335 | prefix-only restart |
| First, 0-1199,1380-1438 | 1,259 | 776 | packed first |
| Edit, 660-1199,1380-1438 | 599 | 335 | packed revision |

For each packed version insert three more copies of its **own** complete
1140–1199 sequence before its actual tail. Prepend the packed first's
first 660 to the packed revision. Cold 2,878 → prefix-only 2,218 →
packed 1,858 inputs, i.e. 22.9% then 35.4% below cold. **Both** short
routes have 776 + 335 key runs: 1199→1380 is still a hold. Thus the
increment over prefix-only is entirely repeated inputs, not fewer
draws or fewer ideal adjacent conversions. With today's sink, 360
conversions write 1,119,744,000 active NV12 bytes at 1080p, not a
measured bandwidth cost. No forecast that remuxing the first file
as well pays. A producer could avoid a second mux by retaining the
single group before the mux pipe, but would have to buffer its 60
compressed AUs, not a single picture. Charge that memory and the
prefix donor. The fixture itself deliberately materializes compressed
controls and reopens files; **never time the checker as the producer**.

## Executable discriminator

[recap_splice.py](../../../cpp/media/tests/delivery/recap_splice.py)
is a private offline oracle for **trusted immutable** artifacts, not a
general parser, cache lookup or publishing command. Minimum acquisition:
one matching L4 NVENC build, one isolated daemon, two built packages,
five serial hardware encodes (5,515 total positions, 1080p30, one step,
no frame cache); no need for two concurrent sessions or raw dumps.
Use one pin, boot, driver, active settings and FFmpeg install throughout.
Use the matching C11 staged edit, not a substitution in an old package.
The historical files were ~3.7 MB each; reserve room for five inputs,
sidecars and three scratch outputs. Reevaluate on a new build; this
does not reproduce historical pixels just because the key pattern holds.

For a separately authorized acquisition in an empty private runtime,
with `first` and `edit` naming those packages and the release CLI on
PATH, the inputs and offline invocation are:

```bash
set -eu
encode() {
  palladion encode "$1" --out "$2" --frames "$3" --preset master-1080p \
    --size 1920x1080 --sink hardware --no-cache
}
encode "$first" A.mp4 0-1438
encode "$edit" B.mp4 0-1438
encode "$edit" S.mp4 660-1438
encode "$first" P.mp4 0-1199,1380-1438
encode "$edit" Q.mp4 660-1199,1380-1438
python3 -I -B "$fixture" A.mp4 B.mp4 S.mp4 P.mp4 Q.mp4 new-check
```

Set `fixture` to the absolute script path and `PALLADION_INSTALL` to
the pinned install. Keep each MP4 with its .mp4.json. Supply Python
3.11+. FFmpeg and FFprobe alone suffice after acquisition. Nothing
under new-check is a deliverable, even on failure after a file closes.

The fixture rejects clock, cadence, codec description and key drift,
then distinguishes failures in this order:

1. Compare the original prefix and **freshly restarted** revision
   suffix against the continuous cold edit. A discrepancy kills that
   transparent restart even if every splice is independently decodable.
   Extract by integer-second stream copy to Annex B, require actual
   IDR + TRAIL and identical parameter sets on extracted units. Reject
   unrecognized syntax (including SEI) rather than claim generic safety.
   Decode each unit in isolation, rebuild with the stock mux arguments,
   verify the closed prefix-only edit before trying templates.
2. Compare all four cold intervals per version by decoded per-picture
   YUV420P hashes. Require the wrong version to be distinguishable.
   Compare packed decodes, including their genuine short tails, to
   the selected cold pictures. A cold periodicity failure kills the
   template, not prefix-only. A tail mismatch rejects packing even
   if the three full repeats themselves matched.
3. Reconstruct **both** files. Require the cold hashes at all 1,439
   positions per version continuously and after fresh seeks in reverse
   order to every sync (read across the next join), plus second 47
   inside the tail. Check packet PTS/DTS/duration, HEVC extradata
   identity and reported colors. This is single-decoder evidence:
   not independent raw-box/VUI parsing, browser testing, audio, or
   proof that another hardware/firmware combination is safe.

The two cold encodes supply strong references, **not** a free hit
oracle on a timed route. To deploy, a hit must be selected before
rendering via the current device keys and authenticated donor; price
that separately. No closed-file speed claim rests on this fixture.
