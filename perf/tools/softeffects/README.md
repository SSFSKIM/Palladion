# Soft effects: a blur kept on the object's own coarse grid

The CPU study that child `B` of the paint design begins with (`docs/doperpowers/specs/2026-12-23-c2-paints-groups-effects-design.md`, section 2). The design draws what goes into a blur on a grid in the object's own space, with cells of a third of the blur's width σ, blurs it there with one short kernel, and reads that small picture through the frame's map. The study asks what this costs in accuracy on real shapes, what to do where the blur is narrow on screen, how to average several colours in linear light, and what to do with uneven maps.

All errors are the worst pixel in codes of 255, and `rms` over all pixels where named, against the exact Gaussian averaged over each pixel.

## The answer

1. **The method holds on real shapes.** With cells of a third, the worst pixel of a blur is 0.2 to 1.0 codes off at the median, by file, and 1.96 at the most, over 1,314 blurs of the three target frames and 12 Commons files. Turning changes nothing: 1.0 at the most in every ten degrees of a quarter turn.
2. **Read the picture over the pixel, not at its centre.** The same nine cells with other weights: add the spline's own second derivatives, scaled by the pixel's size in cells. A read at the centre leaves out the pixel's own width, which costs little on a wide blur, but leaves the picture up to 6 codes off at σ = 1 px and 3 at 1.5. With it, a kept picture stays within 1.5 codes down to σ = 1 px, and 3 down to 0.6.
3. **So keep the picture down to 1 px, not 2,** and let it fade into the narrow method between 1.25 and 1 px. The narrow method (content on the output's pixels, a few taps) is the weaker one everywhere below 2 px: 1.8 codes off at 2 px, 5 to 9 at 1 px, up to 36 at 0.35 px. It is needed only where cells would be far smaller than a pixel. In the Commons files at 1080p this leaves 0.3 million pixels to draw afresh in a moving frame at the most, instead of 2.2.
4. **Mixed, not switched.** A switch at 2 px moves a pixel by more than 2 codes in 47 of 1,567 blurs (by 4.8 at the most), and at 1 px in nearly all. Mixed over the quarter of a pixel, the change of method moves no pixel by more than 0.5 codes a frame for a round blur in a push of 1 or 2% a frame, and 1.7 where it is up to four times as wide as narrow.
5. **The wide side decides,** not the narrow one. A glow whose object is squeezed flat stays kept, and is read once for every four cells the pixel spans, along that direction: 1.5 to 2.7 codes at 6 px. Deciding by the narrow side sends it to the output's pixels, where it is 43 to 64 codes off and crawls by up to 55 codes a frame. The reads stay bounded, because the squeezed object covers fewer pixels as each needs more.
6. **Several colours in linear light: convert each fragment before the mean.** 1.9 codes at the most on detail finer than a cell. Drawing on a finer grid and converting after is 54, 37 and 27 codes off at two, three and four times the resolution. Six fragments are enough even for confetti smaller than a cell.
7. **As such a blur fades to nothing its mean must go back to the frame's own,** or it ends on a jump: 73 codes on the fixtures. Weighting the converted mean by a smooth step of σ from 0 to 1 px removes the jump and adds nothing to what the fade itself changes.
8. **Nine blurs in ten need alpha alone:** 279 of the target frames' 299, 1,198 of the Commons files' 1,300, 1,661 of 2,044 in the emoji. Of the rest, most are one shape with a gradient.

## What the pictures need

`blurs.py count` over the files. A blur is one Gaussian; a filter can hold several.

| | Three target frames | 50 Commons files | 257 Fluent emoji |
|---|---|---|---|
| Gaussians | 299 | 1,300 | 2,044 |
| Alpha: a shadow, or content of one colour | 279 | 1,198 | 1,661 |
| Colour: one shape with a gradient | 6 | 19 | 303 |
| Colour: several | 12 | 81 | 80 |
| Colour, blurred in linear light | none | 89 | none |
| Uneven (wide over narrow above 1.02) | 6, at most 5.4 | 234, at most 3.3 | none |
| Wide side over 2 px, narrow side under | none | 12 | none |
| Inside another blurred group | 5 | 57 | none |

Numbers of 16 bits held for one frame at 1080p, a colour counting four: at most 12.1 million in a target frame and 13.3 in a Commons file when kept from 1 px (8.4 and 4.5 from 2 px); at 4K 15.0 and 17.3. That is 35 MB at the most.

## The method on every blur of the files

Each blur where its file puts it on a 1080p frame, σ from 2 px (Limpet, Anime_Girl, Scaphopoda, Subduction and Hawaiian Eruption from 1 px). `cells`. The worst pixel of a blur: median, 90th percentile and most over the file's blurs.

| File | Blurs | Third, at the centre | **Third, over the pixel** | Third, bilinear | Half | Quarter |
|---|---|---|---|---|---|---|
| Landscape | 108 | 0.23 0.39 0.88 | **0.19 0.33 0.65** | 1.22 1.72 2.35 | 0.52 0.80 1.47 | 0.21 0.31 0.51 |
| Cell | 100 | 0.29 0.62 0.98 | **0.22 0.42 0.51** | 1.06 1.86 2.48 | 0.52 0.96 1.65 | 0.19 0.32 0.39 |
| Calculus | 18 | 0.40 0.54 0.55 | **0.38 0.48 0.54** | 1.10 1.38 1.69 | 0.86 1.19 1.28 | 0.21 0.36 0.46 |
| Saltwater_Limpet | 596 | 0.86 2.17 3.03 | **0.35 0.64 1.27** | 1.26 2.84 4.42 | 0.66 1.23 3.04 | 0.21 0.47 0.69 |
| Anime_Girl | 264 | 0.61 1.81 4.54 | **0.45 0.77 1.96** | | 0.87 1.35 3.60 | 0.36 0.55 1.34 |
| Scaphopoda | 106 | 0.90 1.81 4.09 | **0.59 0.86 1.16** | | 1.17 1.69 2.07 | 0.43 0.64 0.88 |

The other Commons files lie between 0.2 and 1.2. Taps to 3 σ in place of 3.4 cost about 0.4 codes more. Cells of a half would take under half the memory for about twice the error; a third is the better place, since what is left there comes from N5's 64 samples where edges meet, not from the grid.

Content that a cell cannot resolve (`fixtures`: hairlines a seventh of a cell wide, 60 crossing strokes, confetti) is within 1.9 codes.

## A push through the narrow width

39 blurs, 240 frames each from σ = 0.05 to 6 px, every frame scored. The worst pixel over all of them, near these widths:

| σ, px | Output's pixels, few taps | Kept, at the centre | **Kept, over the pixel** |
|---|---|---|---|
| 0.34 | 36.1 | 41.1 | 12.5 |
| 0.49 | 33.3 | 25.5 | 4.3 |
| 0.62 | 23.8 | 14.8 | **2.9** |
| 0.79 | 16.2 | 8.8 | **2.0** |
| 1.01 | 9.4 | 6.1 | **1.5** |
| 1.45 | 3.8 | 3.1 | **1.0** |
| 2.08 | 1.7 | 1.5 | **1.0** |
| 4.27 | 1.7 | 0.7 | 1.0 |

The taps are `exp(-n²/2s²)` with `s` solved so that their variance is exactly σ²; they go to a single tap as σ goes to 0, and nothing pops there. Giving them the variance that a read at the centre has made them worse everywhere under 2 px. The error left in them is the output's grid: a pixel holds only its mean, so a blur of a third of a pixel cannot know where in the pixel the edge lay.

`swap` puts every round blur at these widths, in four places against the pixels, and takes the distance between the two methods (1,567 blurs, with the fixtures):

| σ, px | Median by file | Most | Blurs over 2 codes |
|---|---|---|---|
| 1.0 | 2.9 to 6.0 | 12.3 | nearly all |
| 1.5 | 1.2 to 3.4 | 5.8 | 585 |
| 2.0 | 0.8 to 2.4 | 4.8 | 47 |
| 2.5 | 0.5 to 1.4 | 3.2 | 6 |

## The rule on moves

`rule`: 10 blurs a run, a push out at 1% a frame through every width down to 0.3 px, and a flip about an axis in 60 frames. The jump is what the change of method alone does to a pixel in one frame. The errors are the worst pixel over the whole move, which for a push out ends in the narrow method whatever the rule.

| | Narrow side, switched at 2 px | | Wide side, mixed 2.5 to 2 px | | **Wide side, mixed 1.25 to 1 px** | |
|---|---|---|---|---|---|---|
| | jump | error | jump | error | jump | error |
| Push out, twice as wide as narrow, wide side over 2.5 px | 0.7 | 2.5 | 0.2 | 0.8 | 1.1 | **0.8** |
| Push out, 4 times, wide side over 2.5 px | 0.0 | 10.3 | 0.8 | 1.4 | 1.6 | **1.4** |
| Flip, σ 6 px | 0.7 | 46 | 0.0 | 2.7 | 0.0 | **2.7** |
| Flip, σ 3 px | 0.8 | 61 | 0.0 | 5.7 | 0.0 | **5.7** |
| Flip, σ 2.2 px | 0.9 | 58 | 0.0 | 34 | 0.0 | **6.2** |

What is left in the flips is their last frames, when the narrow side is under a fifth of a pixel.

`uneven` has both methods for each pair of widths. The kept picture's error follows the narrow side alone: 0.4 at 1.4 px, 0.7 at 1, 1.1 at 0.35, 2.6 at 0.25, 10 at 0.12. The output's pixels for the same: 2.5, 4.0, 19, 22, 60. They need a pass along the rows and one along a slanted line, and where the content is squeezed to a thread the slanted taps bead along it.

## Several colours in linear light

Four fixtures and both confettis, blurred in linear light, cells of 2 px (`colours`); worst pixel: median, 90th percentile, most.

| | Fixtures | Files |
|---|---|---|
| N5's mean of encoded values, converted after | 15.9 36 59 | up to 5.0 |
| on a grid twice as fine | 10.4 23 54 | 2.2 |
| three times | 7.3 16 37 | 1.5 |
| four times, 16 times the cells | 5.6 12 27 | 1.2 |
| **Each fragment converted before the mean** | **0.5 1.5 1.9** | **1.2** |

The files' own several-colour blurs need this far less than the fixtures do, since a colour there is rarely finer than a cell. Converting costs one table read a fragment and channel, in the kernel that draws a blur's content.

`vanish`: 39 blurs of several colours fading from 2 px to nothing in 120 frames. The fade itself changes a pixel by up to 3.9 codes a frame. With the mean in linear light to the end, the last step to the sharp picture is 73 codes; with the weight, none.

## A blur inside a blurred group

The inner picture is read on the outer one's cells, by the same rule with cells in the place of pixels. Two Gaussians in turn are one, so the ideal is known: within 0.3 codes while the inner σ spans at least 0.6 cells of the outer grid. At 0.15 cells a kept inner picture is 8.6 codes off and the few taps 0.5, so the rule's lower end is needed here too.

## The program

- **Content** comes from N5's scalar definition (`coverage2d::Model`) on whatever grid an arm asks for: its area rules, its 64 samples where edges meet, its six fragments. Gradients are read at a cell's centre. Pictures are rounded to 16 bits after each pass.
- **The exact picture** is the content on a grid of at least six cells a σ (at most eight a pixel), blurred to 5 σ and averaged over each pixel. For slanted maps it is a kept picture with cells of a tenth, read many times a pixel. `check`: against the closed form on an edge, 0.17 codes at σ = 0.3 px and under 0.08 from 0.6 px; the two against each other on the files' blurs, 0.15.
- **Left out:** clips and blurs inside a blurred group, dashes, text and pictures in the files' content (`count` names how many), the GPU's own rounding, and speed.

```
python3 blurs.py count FILE.svg...
python3 blurs.py export DIR FILE.svg...      # then on a Linux host:
pld-soft-effects cells|colours|push|swap|turn|squeeze|uneven|rule|vanish|nested|check DIR/*.blurs
```

`LEAST`, `MANY`, `FRAMES`, `FROM`, `TO`, `SIGMA`, `SPEED`, `SIZE`, `CELLS` and `THREADS` set a run's range from the environment. The target frames are in `~/.local/share/palladion-illustration-target/svg/`, the Commons and emoji files in S2's sets; neither is committed.
