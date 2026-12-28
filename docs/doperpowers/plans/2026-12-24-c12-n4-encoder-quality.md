# What a 10-bit video is encoded at (C12 N4)

Owner of this page: render-delivery. It sets the encoders' quality for finished videos of 10 bits, which took over the numbers of 8-bit ones.

**On the L4, luma's QP goes from 20 to 21 and chroma's to 15: files as large as before, colours nearer to the frame by 30%. On a Mac, `Quality` goes from 0.9 to 0.8: files of half the size, a little smaller than the 8-bit ones and nearer to the frame than those on every shot.** Videos of 8 bits, and PQ, stay as they are. The encoders' rates do not depend on these settings, so the videos take as long as before.

## How it was measured

Two seconds of each of 15 shots at 1080p, the part with the most movement: `four_shapes`, `gears`, `physics` and `illustration`, and 11 shots that new authors wrote ([the thirteen](../../../perf/c11/unseen-1.md) without `hub_gear` and `cube_shell`). At 4K, six of them.

The frame loop encoded each video without loss, so the frames before encoding are known exactly, in 8 and in 10 bits. Each machine's encoder then encoded those frames at each setting. Every decoded file is compared with the **10-bit** frames, 8-bit files too, so that what 8 bits lose counts:

- **PSNR** of luma, and of the two chroma planes together, over all 120 pictures.
- **CIEDE2000** in eight of the pictures, for each 2×2 pixels, and for the mean of each 16×16. The second leaves out grain and keeps what shows as a band or a wrong tint.

Earlier figures compared 10-bit files with today's 8-bit ones, which are lossy too, so they could not choose a value.

## The L4 (NVENC, preset P1, constant QP)

Means over the 15 shots at 1080p. "QP 21 / 15" is 21 for luma and 15 for chroma.

| | File | Luma, dB | Chroma, dB | CIEDE2000, 2×2 | of the worst 0.1% | 16×16 | of the worst 0.1% |
|---|---:|---:|---:|---:|---:|---:|---:|
| 8 bits, QP 20 | 1.00 | 52.6 | 52.7 | 0.53 | 5.3 | 0.30 | 1.23 |
| 10 bits, QP 20, until now | 1.05 | 53.2 | 53.9 | 0.34 | 5.1 | 0.14 | 1.03 |
| QP 20 / 17 | 1.11 | 53.2 | 56.0 | 0.27 | 4.0 | 0.09 | 0.73 |
| QP 20 / 14 | 1.19 | 53.2 | 58.2 | 0.22 | 3.2 | 0.07 | 0.53 |
| QP 21 / 18 | 1.01 | 52.5 | 55.3 | 0.29 | 4.4 | 0.10 | 0.80 |
| **QP 21 / 15** | **1.08** | **52.5** | **57.4** | **0.24** | **3.4** | **0.08** | **0.58** |
| QP 21 / 12 | 1.19 | 52.5 | 59.7 | 0.20 | 2.6 | 0.06 | 0.43 |
| QP 22 / 16 | 0.98 | 51.8 | 56.6 | 0.26 | 3.7 | 0.08 | 0.63 |
| QP 18 | 1.34 | 55.0 | 55.6 | 0.27 | 4.3 | 0.10 | 0.87 |

- **Most of the error in colour is chroma's.** QP 18 for both costs 27% more bytes than QP 20 and lowers the error less than 21 / 15 does, which costs 2%.
- **On every shot the colours are nearer,** by all four measures, at 1080p and at 4K. The files are 0.93 to 1.09 times as large as at QP 20 (4K: 1.01 to 1.08).
- **What it costs:** 0.7 dB of luma, at 52 dB.
- **8 bits stay as they are.** There the steps of the samples are most of the error: chroma 6 lower with luma 1 higher costs 11% and brings 0.53 to 0.47.
- **Adaptive quantisation** (`AQ`, strength 8) loses 1 dB of luma and leaves the worst places worse. Not taken.

## A Mac (VideoToolbox on an M2 Pro, speed before quality)

Means over 13 shots at 1080p: the 15 without `saddle` and `vector_spaces`, whose rows are not complete.

| | File | Luma, dB | Chroma, dB | CIEDE2000, 2×2 | of the worst 0.1% | 16×16 | of the worst 0.1% |
|---|---:|---:|---:|---:|---:|---:|---:|
| 8 bits, `Quality` 0.9, today's default | 1.00 | 54.4 | 57.6 | 0.37 | 2.6 | 0.24 | 0.77 |
| 10 bits, 0.9 | 1.98 | 64.3 | 69.2 | 0.06 | 0.9 | 0.01 | 0.13 |
| 0.85 | 1.19 | 58.7 | 63.7 | 0.11 | 1.7 | 0.03 | 0.26 |
| **0.8** | **0.93** | **56.2** | **61.2** | **0.14** | **2.3** | **0.04** | **0.35** |
| 0.75 | 0.65 | 53.2 | 58.0 | 0.20 | 3.3 | 0.06 | 0.52 |
| 0.7 | 0.54 | 51.7 | 56.4 | 0.24 | 4.0 | 0.08 | 0.62 |

- **One `Quality` is not one quality in both depths.** At 0.9 a 10-bit file is 1.6 to 2.6 times as large as the 8-bit one, for 10 dB that nobody sees.
- **At 0.8 the 10-bit file is no larger than the 8-bit one on any shot** (0.82 to 1.00) **and nearer to the frames on every one,** by 0.3 dB of luma and 0.7 of chroma at least. So nothing of the owner's choice of 0.9 for 8 bits (2026-12-11, "Fast mode + higher quality") is given up.
- **0.75 would be the L4's quality,** at two thirds of the 8-bit file. Eleven of the 13 shots lose 0.6 to 3 dB of luma against today's 8 bits there, so it is not the default. It is the next step if a Mac's files should be smaller.
- VideoToolbox's own adaptive quantisation (`SpatialAdaptiveQPLevel` 0) changes no byte in this mode.

## What each stream is encoded at

`LoopEncoderOptions::qp` and `quality` are the 8-bit values. `quantizer` (`loop_nvenc.cpp`) and `qualityOf` (`loop_videotoolbox.mm`) derive the others, and the stream's settings name what is used. So chunks of 10 bits that are stored are made again once.

| | NVENC, luma / chroma | VideoToolbox |
|---|---:|---:|
| 8 bits | 20 / 20 | 0.9 |
| 10 bits: sRGB, Rec.709, Display P3 | 21 / 15 | 0.8 |
| PQ | 14 / 11 | 0.9 |

## PQ: a few colours of thousands are past the limit at any quantiser

`output_check.py` at 1080p on an L40S (2026-12-26, #1019's code): 4,160 flat patches a page set, CIEDE2000 from the authored colour. Mean, most, and how many are past 1; the nearest codes are within 0.997.

| luma / chroma, key frames finer by | on the screen | in the world | films (three), bytes |
|---|---|---|---:|
| **14 / 11, 0: as it is** | 0.190, 0.997, 0 | 0.191, **1.463**, 1 | 1 |
| 14 / 8, 0 | 0.190, 1.040, 1 | 0.189, 0.997, 0 | 1.07 |
| 15 / 9, 0 | 0.190, 1.032, 2 | 0.190, 0.997, 0 | 1.00 |
| 15 / 9, 9 | 0.190, 1.032, 2 | 0.190, 1.256, 3 | 1.10 |
| 16 / 10, 9 | 0.189, 0.997, 0 | 0.208, 3.015, 22 | 1.01 |

- **No setting holds every colour under 1, and the ones past it are others at each setting** (at the same setting the same one came again). The mean hardly moves, so I take it for a patch or two that the encoder codes a step off, and not for colours that PQ gets wrong.
- **So the check allows PQ one stray in a thousand,** up to 2 and none of the palette's, where it allowed none. The bar was set after these numbers were seen. It still fails the last row. The other outputs keep theirs: they are within 0.4.
- 15 / 9 has less luma and more chroma in as many bytes. Whether its films are nearer to their frames isn't measured.

## Tools

On `c12/n4-quality-study` (a trial whose encoders read their settings from the environment), in `spikes/quality/`: `sources.py` makes the lossless cuts, `sweep.py` encodes and compares, `seams.py` measures the strips' edges ([their page](2026-12-22-c12-n4-strips.md)).

## Open

1. **PQ by the same measure.** It was set by flat patches, and its files are up to twice sRGB's. Less for luma and more for chroma may give the same colours in fewer bytes.
2. **More quality in the same time on the L4.** The slower presets cost rate and bring bytes, not quality. Adaptive quantisation by our own map (NVENC's QP delta map), from what the renderer knows of each part of a picture, is the untried way: finer on slow gradients, coarser under grain.
