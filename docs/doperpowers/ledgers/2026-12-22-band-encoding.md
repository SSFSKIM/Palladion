# Encoding only the rows that change: is it possible?

For Palladion-advisor. Private study, nothing built into the engine. **So far nothing rules it out on NVIDIA; Apple's encoder offers no control that would make it safe.** One property decides it on NVIDIA. The test for it works on x265 and has not run on a GPU.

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

**What makes 1 and 2 plausible.** NVIDIA's header (`nvEncodeAPI.h` 13.0, `NV_ENC_CAPS_SUPPORT_CONSTRAINED_ENCODING`) says that in a constrained picture "in-loop filtering is disabled across slice boundaries and prediction vectors for inter macroblocks in each slice will be restricted to the slice region". NVIDIA's programming guide does not mention the mode. The wording leaves two things open: whether interpolation, which reads up to four rows further than the vector, is kept inside too, and what "region" means when a strip is the whole picture of its session.

**A problem that is absent.** Motion candidates from earlier pictures would differ after joining. NVENC's stream here has them off in its parameter set (palladion-e4's table).

**The Mac.** Three ways remain: strips whose edge rows are flat and still, so that padding equals the real rows; coding changed strips without any prediction from earlier pictures, at a cost in file size; or neither. None is tested. Repeating whole held pictures works there already and is worth 1.6 times on the owner's chapters.

## The first test

`spikes/bandencode/splice.py`. Two videos share one band of rows and differ elsewhere. The band's slices move into the second video and must still decode to the same pixels. Texture crosses the band's edges in every frame and continues beyond them, so an encoder that is free to look outside will. Two questions, and the second is the one a real use asks (palladion-e4 pointed out the gap):

- **Slices of one picture:** the band is a slice of a larger picture, so its edges are slice edges. This is what NVIDIA's sentence is about.
- **A session of its own:** the band is a whole picture, so its edges are picture edges. HEVC lets an encoder predict from the padding past those. After joining, the decoder reads the neighbouring strip there. The band's slices get a new address in the other video's pictures.

| | x265 (run) | NVENC (not run) |
|---|---|---|
| Joined onto a band that held other pixels | fails, as it must | – |
| Slices of one picture, plain | exact: x265 keeps vectors inside its slices | must fail, or the content proves nothing |
| Slices of one picture, constrained | – | **question 1** |
| Own session, flat and still at its edges | **exact** | must be exact: it checks the join |
| Own session, plain | fails, by up to 207 levels | must fail |
| Own session, constrained | – | **question 2** |

So the join itself works: address rewritten, coded blocks untouched, decoded exactly by FFmpeg. And the danger at a strip's edge is real: x265 does look past it.

**The first L4 run (1903ffb11) asked nothing.** Its constrained and plain streams are byte-identical. NVIDIA's header needs a switch for the session and another for each picture (`constrainedFrame`), and FFmpeg sets only the first. The L4 does report support, since FFmpeg refuses the option without it. `constrain.c`, a thin wrapper around NVIDIA's library, now sets both and turns off filtering across slices. The parameter sets and slice QPs of the two streams were equal, and the band's first slice was byte-identical, so its wrong pixels in frame 0 came from filtering at the edges.

If question 1 passes and question 2 fails, each strip's session can carry a block row of its neighbours above and below, in slices of their own that are dropped when joining. That costs 64 rows a strip.

```sh
python3 spikes/bandencode/splice.py nvenc build/splice   # one or two minutes, untimed
```

**Then, only if one of the two is exact:**
1. The cut: 4, 6 or 8 strips, chosen from gpu-driven-rendering's masks by the area they would encode.
2. Speed: strips per second at that height with all the sessions open, since the L4 has two encoders for all of them. If a strip of 192 rows is not at least about three times as fast as a whole picture, stop.
3. Partial "same as before" slices around the strips, decoded by FFmpeg and NVDEC.
4. File size and quality against the ordinary file at equal settings, and a look at the borders in a slow pan, where a seam would show.

**Not considered yet:** scene cuts and key frames (every strip must start one together), rate control other than constant QP, and 4K, where NVENC already splits a picture between its two engines.
