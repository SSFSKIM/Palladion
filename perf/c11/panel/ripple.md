# What if a revision shifts a whole passage by one frame?

**It is not enough to search the old parts by content. The revised
file needs to be able to change its boundaries.** On the accumulation
chapter a 12-position grid would feed 19,409 positions back to the
encoder by index, or 15,053 searching all old parts. With flexible
boundaries we actually re-encoded **2,021**, joined the whole video
and narration, then decoded the result. This is evidence about work
and feasibility, not a rendering or encoding speedup.

Use real decoded timelines rather than synthetic edits of a few seconds.
This is a **revision stress**, not a representative mix. It complements
[the same-length edit study](../parts.md) and [the two clock
controls](../edits.md). Start from the [master audit](masters.md):
five repair pairs selected before inspecting packet matches, plus
seven more deliberately enriched for edits that could shift pictures.
Keep the two sets separate. No AMC 10 or A1.

The input for each position is SHA-256 of the whole decoded 1080p
8-bit YUV420p frame, not an engine render key, frame index, independent
plane hash or packet digest. The [tape](ripple.jsonl.gz) stores equality
labels local to each original/repair pair and a digest of the ordered
frame hashes per version. A picture can recur anywhere, including a
second use of the same old part. These decoded edits include effects
of the original H.264 compression. An engine cannot know this equality
before rendering; a producer could instead use a verified sequence of
render keys under the same settings. This model gives it perfect
knowledge of the final timeline, and retains all independent parts.
It does **not** use the H.264 keyframe boundaries as lossless resets.

## Separate *finding* a passage from *placing* it

The original is always encoded completely. Cut at multiples of six
or twelve positions from zero, including a possibly shorter tail.
Each part is independently decodable. The revision may copy a part
only in full and only for an identical sequence of pictures:

- **Fixed:** same partition, same position.
- **Relocate:** same partition, any old part. A passage shifted by one
  frame can still miss every old boundary.
- **Rephase:** choose new boundaries. Each output unit can be a whole
  old part, including its short tail, or a freshly encoded run of 1 to
  the original maximum number of frames. A dynamic program minimizes
  fresh input positions over all partitions. Also report **priced**:
  charge one additional position-equivalent per output part as a
  sensitivity check. This is not a measured conversion. Break ties by
  fewer output parts and then fewer fresh starts.

Count independent fresh units, copies, and forward-contiguous reads
of the old sequence separately. For repeated sequences prefer an exact
match at the same position, then the first matching old part. This does
not minimize seeks. Each fresh part interrupts a read span; read spans
are **not** file-open counts. The experiment uses a file per part. A
new boundary can change the number of joins, index entries, resets
and bytes even at the same number of encoded positions. Do not feed
variable-length plans to the fixed-size [lossless reader](../lossless.py).

## Replay of twelve pairs

Fresh positions in the revision only; count all original positions
once in addition for each independent trial. The primary five are
101,311 original / 101,326 revised positions; the targeted seven are
147,884 / 148,173. These groups are not population weights.

| Selection | Maximum | Fixed | Relocate | Rephase | Improved over relocate | Output parts: fixed → flexible |
|---|---:|---:|---:|---:|---:|---:|
| Primary five | 6 | 18,786 | 18,552 | 12,135 | 1 / 5 | 16,888 → 16,891 |
| Primary five | 12 | 18,852 | 18,840 | 12,255 | 1 / 5 | 8,445 → 8,448 |
| Follow-up seven | 6 | 68,871 | 51,364 | 23,199 | 5 / 7 | 24,697 → 24,706 |
| Follow-up seven | 12 | 69,105 | 61,929 | 23,415 | 6 / 7 | 12,351 → 12,360 |

Adding a cost of one per output part did not change these totals.
The difference is **concentrated**. In the primary group at 12,
rephasing avoids 6,585 revision encoder inputs compared with relocation,
but one chapter accounts for the entire gain. The second group is a
stress selection, not evidence that this happens in six of seven edits
in normal use.

Repetition creates a second problem. The initial source choice for
the 12-position flexible plans uses 135 read spans in the primary
group and 604 in the follow-up. Pick the longest contiguous source
prefix instead, retaining the identical segmentation and fresh work:
**22 and 46**. This minimizes spans given the partition, not overall
wall time. Taking the longest prefix cannot leave more spans than a
shorter choice: discard the covered units from the start of the shorter
choice's remaining reads. It does not require copying every duplicate
from the first place it appeared.

## Production-length assembly proof

One deliberately hard case from the second group,
`calcab-u6c01-accumulation`, on Linux x86-64, FFmpeg 9.1. The
[three receipts](ripple-result.json) share one old part bank. The
first two also share the newly encoded parts, with different source
choices. We used the real decoded movies as input, **not**
Palladion renders and not previously lossless source pictures.

1. Independently encode all 19,987 old positions in 1,666 Matroska
   files (960,103,808 bytes). One CPU FFV1 level-3 encoder per part.
2. Decode the full repaired MP4 to verify its input identity. Only
   174 fresh parts (112,885,212 bytes) enter the new encoder processes.
   Select 1,498 complete old parts (846,285,512 file bytes including
   wrappers), making 1,672 output parts, five more than fixed.
   Total encoder inputs, original plus revision: 22,008.
3. [Remux](ripple_join.cpp) the complete units without image decoding
   in the joiner. Preserve ordered AAC packets from the revision.
   Round each absolute source presentation start to milliseconds and
   compute video durations from successive boundaries. Preserve all eight
   pairs of tied AAC starts. Video starts at 23 ms; the file ends at
   666,591 ms. Check the 30 Hz clip by its actual starts and end,
   not by summing nominal packet durations.
4. The output is 974,384,429 bytes. The second join reuses the already
   encoded parts, selecting different equivalent sources: **164 → 19**
   logical read spans. Each join still opens 1,672 files. Decode and
   check **all 19,997 pictures**, every presentation timestamp, all
   28,720 AAC payloads and the decoded stereo PCM sequence on both
   flexible results. Both track ends and the container end round to
   the same millisecond. The YUV sample hashes and PCM hashes match the repaired
   reference. The FFV1 path explicitly marks TV range where the H.264
   input was untagged. This is sample equality, not identical metadata,
   display appearance or byte identity of Matroska containers.
5. Run the **fixed** plan against the same original bank. It needs
   1,618 fresh parts (928,507,746 bytes) and 49 copied parts, totaling
   39,396 encoder inputs including the original. The same full-file
   checks passed. Its final output is **45,777 bytes smaller** despite
   17,388 more fresh inputs. Rephasing cuts those inputs by 89.6% on
   the revision, 44.1% including the original, not the size of the
   file that must be written. Relocation alone is modeled, not muxed.

No recovered time is claimed. The decode for the oracle and access
to the whole future sequence are not a live editing interface. This
does not exercise native GPU readback, live admission, resource limits,
arbitrary user files, resampling, HDR or edits to the audio itself.
Keep packet handling restricted to the pinned reference and controlled
units from this experiment.

## Reproduce

The [planner](ripple.py) and tape checks need no reference media.
The optional Linux smoke and [chapter replay](ripple_delivery.py)
need FFmpeg with its development headers. Use a new local executable
path and scratch space for the part bank, fresh parts and output
(allow at least 6 GB free). The replay removes the private working
files after verification. Do not overwrite existing files.

```sh
tools/env python3 -B -m perf.c11.panel.ripple
tools/env sh -c 'c++ -std=c++20 -O2 -Wall -Wextra perf/c11/panel/ripple_join.cpp -o "$1" $(pkg-config --cflags --libs libavformat libavcodec libavutil)' sh "$JOIN"
C11_RIPPLE_JOIN="$JOIN" tools/env python3 -B -m pytest -q perf/c11/panel/test_ripple*.py
tools/env python3 -B -m perf.c11.panel.ripple_delivery "$REF" "$JOIN" "$SCRATCH"
```

An optional `python3 -B -m perf.c11.panel.ripple --collect "$REF"`
under `tools/env` regenerates the raw JSONL on stdout (one pair
per line in selection order). Compare its uncompressed SHA-256 to
`ARCHIVE`. Validate the new labels against the earlier independent
decode counts before replacing any evidence.
