# Encoding only the rows that change: is it possible?

For Palladion-advisor. Private study, nothing built into the engine. **It works on NVIDIA: strips encoded separately join into one picture and decode exactly (L4, 82f543843). Apple's encoder offers no control that would make it safe.** Whether it pays is open: size, then speed.

**Why.** Once the CPU limit is gone, the encoder is next: about 1,000 frames/s per session at 1080p, whatever the picture holds. In C11's three maths videos the smallest band of 64-row steps that covers every change averages 1.8–3.0 of 17 steps, held frames included (12.2 in the illustration; gpu-driven-rendering, 07af19451). That is a ceiling of 5.6–9.6 times less area.

## The idea

Cut the picture into a few **fixed** strips of whole 32-row block rows, each with its own encoder session. For each frame, only the strips that changed are encoded. The others get a hand-written slice that says "same as the previous picture". One HEVC picture is then made of slices from several sources.

Fixed strips, and not one band that moves, because of references. A strip's encoder predicts from its own last picture. In the joined video the picture just before holds exactly those pixels in that strip, since every "same as before" slice copied them. A band that moves would need its new rows in the encoder's reference, which means coding them afresh each time it moves.

## The five questions

| Question | Answer | Basis |
|---|---|---|
| 1. References | Fixed strips make them agree, **if** a strip's motion never reaches outside it. In constrained mode it does not | tested below |
| 2. Filters at the joins | NVENC has a switch for filtering across slices, and constrained mode turns it off too | NVIDIA's header |
| 3. Headers | Address, picture order and reference set are rewritten; the coded blocks are copied bit for bit | palladion-e4's writer does the last two for whole pictures (30e7fd728); the address is new |
| 4. Speed | **Not known.** Cost per small picture, the smallest height, and many sessions at once must be measured | – |
| 5. The Mac | No control over slices, motion range or filters for HEVC in `VTCompressionProperties.h` | Apple's header, macOS 27 SDK |

**What makes 1 and 2 plausible.** NVIDIA's header (`nvEncodeAPI.h` 13.0, `NV_ENC_CAPS_SUPPORT_CONSTRAINED_ENCODING`) says that in a constrained picture "in-loop filtering is disabled across slice boundaries and prediction vectors for inter macroblocks in each slice will be restricted to the slice region". NVIDIA's programming guide does not mention the mode. The wording left two things open: whether interpolation, which reads up to four rows further than the vector, is kept inside too, and what "region" means when a strip is the whole picture of its session. The test answers both: inside, for its settings and content.

**A problem that is absent.** Motion candidates from earlier pictures would differ after joining. NVENC's stream here has them off in its parameter set (palladion-e4's table).

**The Mac.** Three ways remain: strips whose edge rows are flat and still, so that padding equals the real rows; coding changed strips without any prediction from earlier pictures, at a cost in file size; or neither. None is tested. Repeating whole held pictures works there already and is worth 1.6 times on the owner's chapters.

## The first test

`spikes/bandencode/splice.py`. Two videos share one band of rows and differ elsewhere. The band's slices move into the second video and must still decode to the same pixels. Texture crosses the band's edges in every frame and continues beyond them, so an encoder that is free to look outside will. Two questions, and the second is the one a real use asks (palladion-e4 pointed out the gap):

- **Slices of one picture:** the band is a slice of a larger picture, so its edges are slice edges. This is what NVIDIA's sentence is about.
- **A session of its own:** the band is a whole picture, so its edges are picture edges. HEVC lets an encoder predict from the padding past those. After joining, the decoder reads the neighbouring strip there. The band's slices get a new address in the other video's pictures.

| | x265 | NVENC (L4, 82f543843) |
|---|---|---|
| Joined onto a band that held other pixels | fails, as it must | – |
| Slices of one picture, plain | exact: x265 keeps vectors inside its slices | fails, as it must |
| Slices of one picture, constrained | – | **exact** |
| Own session, flat and still at its edges | **exact** | exact, as it must be |
| Own session, plain | fails, by up to 207 levels | fails, by up to 202 levels |
| Own session, constrained | – | **exact** |

So the join itself works: address rewritten, coded blocks untouched, decoded exactly by FFmpeg. And the danger at a strip's edge is real: x265 does look past it.

**Exact** means every luma and chroma value, in the strip and in the rest of the picture, over 90 frames. It is evidence for these settings and this content, not a promise by NVIDIA. The cost shows already: on this harsh clip constrained pictures are 20–28% larger than plain ones.

**The first two L4 runs (1903ffb11, 7ba6185bc) asked nothing.** Its constrained and plain streams are byte-identical. NVIDIA's header needs a switch for the session and another for each picture (`constrainedFrame`), and FFmpeg sets only the first. The L4 does report support, since FFmpeg refuses the option without it. `constrain.c`, a thin wrapper around NVIDIA's library, now sets both and turns off filtering across slices. The parameter sets and slice QPs of the two streams were equal, and the band's first slice was byte-identical, so its wrong pixels in frame 0 came from filtering at the edges.

```sh
python3 spikes/bandencode/splice.py nvenc build/splice   # one or two minutes, untimed
```

## Does it pay?

In this order, stopping where the answer is no (Palladion-advisor):

1. **Size at equal quality, and borders** (`size.py`, fa9f3610b, not run yet): the four videos and a slow pan, as 2, 4 and 8 strips. Up to a few percent more, strips could be a default. Above about 10% they are for previews and edits, since a finished file can always be encoded whole. It also counts how much of each cut really changes per frame.
2. **Speed** (`speed.py`, f8a1ed8ee, not run yet): strips a second on both encoders, and the fixed cost of a picture, which limits how many strips make sense. Whole pictures reach 1,965 frames a second at 1080p and about 500 at 4K (2026-12-10 ledger).
3. **Expected gain** from 1's counts and 2's costs, against whole pictures **with held frames repeated for free**, since repeat pictures are to be on by default (palladion-e4, chat e810b5c8:2537). Counting held frames as a gain of strips would be wrong.
4. **Edits:** encode only the strips and the time range that changed, and put them into the finished file. `edit.py` replaces one strip for one second inside a finished file: exact on x265, everything outside it included, with content x265 can keep inside a strip; not run on NVENC yet. The file needs a fixed cut, constrained strips, one constant QP, equal parameter sets, and a key frame wherever a replaced range starts. A replaced range must also run to the next key frame, because the old pictures after it predict from the old pixels (stopping short fails in the test, in just those frames).

**Decoders.** The spliced sample decodes exactly in FFmpeg, HM, libhevc, NVDEC, Chrome, Safari's engine and Firefox (palladion-e4, 2026-12-22). Phones and an upload are untested, and per palladion-e4 the owner has ruled that no more such checks are needed.

**What rounding to key frames adds.** From the 23 edits in C11's library (`perf/c11/library/README.md`), which change 47 to 2,978 frames:

| Key frame every | Median edit | Shortest edit | All edits together |
|---|---:|---:|---:|
| 60 frames (2 s at 30 fps, today) | 1.08 times its frames | 2.3 times | 1.06 times |
| 30 frames | 1.04 | 1.6 | 1.03 |
| 15 frames | 1.02 | 1.3 | 1.02 |

So closer key frames help only short edits. This takes each edit as one stretch at a random place, which is favourable where its changes are scattered. The library's edits were chosen as examples and are not a sample of authors' work. What closer key frames cost in size comes from the size run.

**Not considered yet:** scene cuts and key frames (every strip must start one together), rate control other than constant QP, and 4K, where NVENC already splits a picture between its two engines.
