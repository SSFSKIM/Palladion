# Are the new renderer's pictures as good?

**Yes, a little more accurate. In every one of 264 pictures drawn blind
from 22 shots, at 1080p and at 4K, its 2D pass is nearer to the exact
picture than the old one's.** 15 of the shots had no part in making it. No
difference in the worst places can be seen without enlarging them, and
in the finished files the encoder leaves nearly the same picture.

[The new renderer's lead in speed](renderer-transfer.md) says nothing about
this. Until now it had been checked against the old one's pictures only, and
against finer ones at four pixels.

## Against the exact picture

Each picture is compared with its exact area: the same shapes cut into
trapezoids and laid over each other without sampling
([`pld-exact`](../../tests/reference/README.md), which shares no code with
either renderer). Six moments a shot, one in each sixth, chosen by a
hash.

| 1080p, old → new | Tuned, 4 shots | **Untouched, 15** | Examples, 3 |
|---|---:|---:|---:|
| PSNR over all pixels | 59.7 → 60.3 dB | 59.6 → **60.3 dB** | 62.4 → 62.7 dB |
| pixels more than 8 codes of 255 off, in a million | 301 → 231 | 154 → **97** | 157 → 139 |
| the worst pixel, codes | 24.6 → 24.6 | 22.7 → 24.4 | 16.9 → 15.8 |
| how the error changes to the next frame, RMS codes | 0.160 → 0.141 | 0.224 → **0.207** | 0.084 → 0.081 |
| pixels where it changes by more than 8 codes, in a million | 156 → 112 | 123 → **96** | 63 → 61 |
| finished file, luma, PSNR | 54.0 → 53.7 dB | 55.0 → 55.0 dB | 59.0 → 59.0 dB |
| finished file, chroma, PSNR | 54.6 → 54.5 dB | 56.4 → 56.3 dB | 60.5 → 60.4 dB |

| 4K, old → new | Tuned, 4 shots | **Untouched, 15** | Examples, 3 |
|---|---:|---:|---:|
| PSNR over all pixels | 62.5 → 62.8 dB | 62.3 → **62.7 dB** | 64.9 → 65.0 dB |
| pixels more than 8 codes of 255 off, in a million | 176 → 160 | 98 → **83** | 95 → 92 |
| the worst pixel, codes | 24.4 → 24.4 | 29.0 → 29.0 | 17.2 → 16.4 |
| how the error changes to the next frame, RMS codes | 0.117 → 0.111 | 0.160 → **0.149** | 0.065 → 0.063 |
| pixels where it changes by more than 8 codes, in a million | 90 → 79 | 63 → **52** | 36 → 36 |
| finished file, luma, PSNR | 56.6 → 56.3 dB | 57.7 → 57.5 dB | 61.7 → 61.6 dB |
| finished file, chroma, PSNR | 57.1 → 57.1 dB | 58.6 → 58.6 dB | 62.8 → 62.7 dB |

The groups are [the speed page's](renderer-transfer.md), with `raindrop`,
made afterwards, among the untouched.

- **The squared error is smaller in all 264.** The gain is largest at small
  sizes: on the untouched shots a third fewer pixels are more than 8 codes
  off at 1080p, and a sixth fewer at 4K.
- **Edges crawl less.** Two rows compare neighbouring frames, where an error
  that moves shows and one that stays doesn't.
- **The worst pixels are about as bad.** They lie where several edges meet in
  one pixel, the tip between two hills or the crotch of an *m*, and both
  passes take the same 64 samples there. In 82 of the 264 pictures it is the
  same pixel. The new pass's worst is the larger in nine, all at 1080p, by at
  most four codes.

![Six of the worst places, 48 pixels wide: exact, the old one's, the new one's, and eight times each one's error](renderer-quality.png)

## With 3D in them

**The two shots that are all 3D are the same from both renderers, to one code of
255. The three that also have flat text or plots differ by up to 16 codes in a
pixel.** 3D has no exact picture here, so this compares the two with each
other: every frame of the library's five such shots, not held out, from
lossless files.

| Least PSNR of a frame, worst pixel | Frames | 1080p | 4K |
|---|---:|---:|---:|
| `cube_shell`, glass, nothing flat | 180 | 95.3 dB, 1 code | 95.1 dB, 1 code |
| `classroom`, a furnished room, nothing flat | 300 | 105.1 dB, 1 code | 108.1 dB, 1 code |
| `expr_surface`, a surface and formulas | 540 | 70.4 dB, 12 codes | 76.3 dB, 10 codes |
| `foundation_seams`, a formula on a card in the scene | 1,696 | 69.5 dB, 12 codes | 74.4 dB, 9 codes |
| `volume`, a see-through solid and equations | 1,103 | 68.5 dB, 11 codes | 75.1 dB, 16 codes |

The 2D passes differ by as much on flat shots, so the text is the likely cause in
the three, but where the pixels lie wasn't recorded. Whether the 3D itself is
right, or good to look at, this can't say. [Record](renderer-solids.json): a tree of the
forty-seventh landing (`e836f9172`), 2026-12-23, NVIDIA L4, 8 bits, one shutter
step.

## In the finished files

`palladion master` of each shot by each renderer: hardware HEVC on an NVIDIA
L4, the preset's settings, 88 files. The same 264 pictures are decoded from
each and compared with the exact one as Y, Cb and Cr.

**The new files are 3% smaller and up to 0.3 dB further off in luma** (over
a group; about a hundredth of a code). The difference comes from held
pictures. Both renderers encode the first one equally well; the old one goes on
encoding it at every frame and comes closer, and the new one repeats it. 16
of the shots hold a picture for 40 frames or more. The first 40 frames of
their longest holds, at 1080p:

| Luma PSNR of a hold's frame | 1st | 2nd | 4th | 6th | 40th |
|---|---:|---:|---:|---:|---:|
| `area_scale`, the old | 51.1 | 52.1 | 52.7 | 52.9 | 52.9 |
| `area_scale`, the new | 51.2 | 51.2 | 51.2 | 51.2 | 51.2 |
| `tangent`, the old | 57.9 | 58.6 | 59.0 | 59.0 | 59.0 |
| `tangent`, the new | 58.1 | 58.1 | 58.1 | 58.1 | 58.1 |

In 11 of the 16 the old one gains 1.0 to 2.0 dB by the sixth frame; in the other
five, half a decibel or nothing. The new file's first frame is never more than 0.02
dB behind.

`four_shapes` and `area_scale` lose most over a shot, 1.0 dB at 4K, for files
19% and 12% smaller; `tangent` saves most, a third, for 0.6 dB. `raindrop`
holds nothing and comes out alike.

The passes were drawn at `d5c035419` of the forty-sixth landing's tree plus this
page's branch, the new renderer chosen by hand (`PALLADION_FRAME_PATH=loop
PALLADION_2D=coverage2d`), 2026-12-22.

## What this doesn't say

- The passes are drawn by their CPU forms, which the GPU's are tested
  against: the new one to the byte, the old one's within one code. The files are
  the GPU's.
- Both renderers and the exact picture take a stroke's outline from the
  same stroker, here at a thousandth of a pixel for the exact one. An error
  of that stroker's own wouldn't show.
- One shutter step and 8 bits, and 3D only against the old renderer: [`FD15`'s
  rows](../../tests/reference/README.md#measures-and-profiles) hold that part.
- Exact area is the usual meaning of a right pixel, not a preference. A
  sharper or softer edge might please more.
- 22 shots of one maker. The held-out ones weren't looked at.

## Replay

```sh
tools/env python3 -B -m perf.c11.renderer_quality        # the tables, from the record
# Anew. The files need a booked device, the rest any CPU; about 25 minutes on 16 cores, most of them raindrop's exact pictures.
tools/env cmake --build --preset release --target palladion palladiond pld-ir pld-overlay-pdl pld-exact pld-compare pld-both-passes
mkdir "$NEW" && tools/env python3 -B -m perf.c11.renderer_quality --packages "$NEW"
tools/env tools/measure python3 -B -m perf.c11.renderer_quality --films "$NEW"
tools/env python3 -B -m perf.c11.renderer_quality --measure "$NEW" --files
mkdir "$SOLIDS" && tools/env tools/measure python3 -B -m perf.c11.renderer_quality --solids "$SOLIDS"  # 45 minutes
```
