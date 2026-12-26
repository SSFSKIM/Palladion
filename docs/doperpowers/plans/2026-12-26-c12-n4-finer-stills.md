# Finer key frames and standing pictures (C12 N4)

Owner: render-delivery. Follows [what a 10-bit video is encoded at](2026-12-24-c12-n4-encoder-quality.md). Built on `c12/n4-cells` for the loop's encoder on Linux, 10 bits.

## Why

A viewer looks longest at what stands still: a formula while it is explained, the ground behind a moving point, a drawing at the end of its shot. Every picture was quantised alike, so that was no nearer to its frame than something in fast motion, where nobody sees the difference. Two things came from it. Faint shapes under a drawn sea had 9 levels of 255 in the frame and 7 in the video (C2's `s09-warships`). And a still ground changed a little every two seconds, at each key frame.

What stands still keeps the quality of the last picture that coded it. That is the key frame of its part, or the picture in which its movement ended. So those two are made finer, and nothing else.

## What it brings

1080p, 10 bits, the first 20 s of nine shots (`accumulation`, `fourier`, `ivt`, `kirchhoff`, `orbits`, `physics`, `projectile`, `rotation`, `vector_spaces`) against the same encoded almost without loss (`spikes/quality/stills.py`). *Finer* is subtracted from the quantiser of 21. *Change at a key frame*: of the pixels that stand still in the frames, rms in levels of 1,023.

| | bytes | brightness, dB | colours, dB | standing pictures, dB | change at a key frame |
|---|---:|---:|---:|---:|---:|
| all pictures alike, as before | 1 | 54.8 | 60.2 | 55.6 | 1.20 |
| key frames finer by 3 | 1.02 | 56.0 | 61.3 | 57.5 | 0.96 |
| by 6 | 1.05 | 56.9 | 62.2 | 59.1 | 0.83 |
| by 9 | 1.08 | 57.6 | 62.7 | 60.5 | 0.74 |
| standing pictures alone, by 7 | 1.01 | 55.1 | 60.5 | 56.8 | 1.26 |
| **every picture finer by 2, for comparison** | **1.21** | 56.7 | 61.9 | 57.5 | 0.98 |

Then both together, on four of them (`fourier`, `physics`, `rotation`, `vector_spaces`), with coarser moving pictures too:

| quantiser, finer by | bytes | brightness, dB | standing, dB | change at a key frame | what moves, dB |
|---|---:|---:|---:|---:|---:|
| 21, nothing | 1 | 54.1 | 53.8 | 1.26 | 44.3 |
| **21, 9: taken** | **1.08** | **57.0** | **58.8** | **0.77** | **44.5** |
| 21, 12 | 1.12 | 57.5 | 60.2 | 0.70 | 44.6 |
| 21, 15 | 1.15 | 57.8 | 61.3 | 0.67 | 44.6 |
| 22, 10 | 1.01 | 56.4 | 58.4 | 0.81 | 43.8 |
| 23, 11 | 0.94 | 55.7 | 58.0 | 0.86 | 42.9 |

- **8% more bytes bring standing pictures 5 dB nearer to their frames.** Spent on all pictures alike, the same bytes bring a sixth of that.
- **The still ground changes 40% less at a key frame.**
- **What moves gets no worse,** and a little better: it is predicted from a finer picture.
- **22 with 10 finer** would give nearly all of it in today's bytes, for half a dB less where something moves. Not taken: picture before size. It is the first step if files should be smaller.
- Beyond 9 each step costs as much and brings half.

**What comes to rest while something else moves,** or in a run of frames that turn out equal one by one, is coded once more, finer, when it has stood for a fifth of a second. The first 20 s of five shots, with and without that. *Came to rest*: pixels that have moved since the last key frame and have stood for 14 pictures or more.

| | bytes | came to rest, dB: before → now | share of all pixels |
|---|---:|---:|---:|
| `accumulation` | 1.004 | 55.8 → 56.8 | 4.4% |
| `fourier` | 1.007 | 52.8 → 54.0 | 4.0% |
| `projectile` | 1.007 | 49.9 → 52.8 | 0.6% |
| `rotation` | 1.004 | 55.7 → 56.5 | 9.8% |
| `vector_spaces` | 1.020 | 55.9 → 57.9 | 8.2% |

1.6 dB for 0.8% of the bytes. The same from every picture alike would cost over ten times as many. It is less than the 5 dB of a whole standing picture, since most of what comes to rest lies in a cell in which something else goes on.

It costs no time: seven videos at 1080p 11.99 and 12.05 s, two at 4K 6.49 and 6.44 (`palladion-l4`, medians).

**Faint shapes under a drawn sea** (C2's `s09-warships`, standing for 2 s): pixels 8 to 60 of 1,023 from the ground are 0.55 rms from the frame, where they were 1.39; the whole picture 59.6 dB for 52.4. The file has 119 kB for 71.

## How

- **A key frame,** and **a picture that stands for a fifth of a second or more,** are quantised 9 finer. Both are known when the picture is handed over, by its commit, so the bytes stay the same from run to run. A picture that turns out to stand only by later commits is coded once more, and so is a cell that has stood for as long while others move.
- **Each session's constant quantiser is set before such a picture and set back after it** (`nvEncReconfigureEncoder`, no reset). It costs no time that can be measured: 600 pictures, every second one finer, take 609.8 ms for 609.6. The parameter sets of the stream don't change, so parts still join.
- **Whole videos take no longer.** `palladion-l4`, median of five, before and now: nine at 1080p (26,500 pictures) 26.57 and 24.14 s together, of which 2.2 s is `kirchhoff`'s own scatter; three at 4K 8.95 and 8.98 s. Their files are 6% and 8% larger. `projectile`, the smallest at 0.8 Mbit/s, is 22% larger, the most of them.
- NVENC's other way, a map of differences given with a picture (`NV_ENC_QP_MAP_DELTA`), isn't usable for single pictures: the driver goes on using an old map for later pictures that come without one.
- 8 bits and PQ stay as they are, not measured. VideoToolbox has one quality for all pictures of a session in the mode that we use.

## Open

- **What comes to rest beside something that moves in the same cell** keeps the quality it had in motion until the next key frame.
- PQ by the same measure, and 8 bits.
- C11's viewer on it.
