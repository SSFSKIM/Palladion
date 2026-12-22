# Encoding only the rows that change: is it possible?

For Palladion-advisor. Private study, nothing built into the engine. **So far nothing rules it out on NVIDIA; Apple's encoder offers no control that would make it safe.** One property decides it on NVIDIA, and the test for it is ready but has not run on a GPU.

**Why.** Once the CPU limit is gone, the encoder is next: about 1,000 frames/s per session at 1080p, whatever the picture holds. In C11's three maths videos the smallest band of 64-row steps that covers every change averages 1.8–3.0 of 17 steps, held frames included (12.2 in the illustration; gpu-driven-rendering, 07af19451). That is a ceiling of 5.6–9.6 times less area.

## The idea

Cut the picture into a few **fixed** strips of whole 32-row block rows, each with its own encoder session. For each frame, only the strips that changed are encoded. The others get a hand-written slice that says "same as the previous picture". One HEVC picture is then made of slices from several sources.

Fixed strips, and not one band that moves, because of references. A strip's encoder predicts from its own last picture. In the joined video the picture just before holds exactly those pixels in that strip, since every "same as before" slice copied them. A band that moves would need its new rows in the encoder's reference, which means coding them afresh each time it moves.

## The five questions

| Question | Answer | Basis |
|---|---|---|
| 1. References | Fixed strips make them agree, **if** a strip's motion never reaches outside it | reasoned; the open part is tested below |
| 2. Filters at the joins | NVENC has a switch for filtering across slices, and constrained mode turns it off too | NVIDIA's header |
| 3. Headers | Address, picture order and reference set are rewritten; the coded blocks are copied bit for bit | palladion-e4's writer does the last two for whole pictures (30e7fd728); the address is new |
| 4. Speed | **Not known.** Cost per small picture, the smallest height, and many sessions at once must be measured | – |
| 5. The Mac | No control over slices, motion range or filters for HEVC in `VTCompressionProperties.h` | Apple's header, macOS 27 SDK |

**What makes 1 and 2 plausible.** NVIDIA's header (`nvEncodeAPI.h` 13.0, `NV_ENC_CAPS_SUPPORT_CONSTRAINED_ENCODING`) says that in a constrained picture "in-loop filtering is disabled across slice boundaries and prediction vectors for inter macroblocks in each slice will be restricted to the slice region". NVIDIA's programming guide does not mention the mode. The wording leaves two things open: whether interpolation, which reads up to four rows further than the vector, is kept inside too, and what "region" means when a strip is the whole picture of its session. For the second, a strip can carry one spare slice of rows above and below that is thrown away.

**A problem that is absent.** Motion candidates from earlier pictures would differ after joining. NVENC's stream here has them off in its parameter set (palladion-e4's table).

**The Mac.** Three ways remain: strips whose edge rows are flat and still, so that padding equals the real rows; coding changed strips without any prediction from earlier pictures, at a cost in file size; or neither. None is tested. Repeating whole held pictures works there already and is worth 1.6 times on the owner's chapters.

## The first test

`spikes/bandencode/splice.py`. Two videos share one band of rows and differ elsewhere. The band's slices move from one stream into the other, and must still decode to the same pixels. Texture crosses the band's edges in every frame and continues beyond them, so an encoder that is free to look outside will.

Checked without a GPU, on x265: a splice that must work is exact, and one that must fail does, by up to 184 levels. (x265 keeps its vectors inside slices by itself.) On an NVIDIA machine, plain slices are the control and must fail; if they pass, the content proves nothing and the program says so.

```sh
python3 spikes/bandencode/splice.py nvenc build/splice   # about a minute, untimed
```

**Then, only if constrained slices are exact:**
1. Speed: pictures per second at heights from the smallest allowed to 1088, with one session and several. If a strip of 192 rows is not at least about three times as fast as a whole picture, stop.
2. The join: one strip's session, header addresses rewritten, "same as before" slices around it, decoded by FFmpeg and NVDEC and compared with the encoder's own reconstruction.
3. File size against whole pictures. Each strip adds a slice header to every frame, and nothing can be predicted across its edges.

**Not considered yet:** scene cuts and key frames (every strip must start one together), rate control other than constant QP, and 4K, where NVENC already splits a picture between its two engines.
