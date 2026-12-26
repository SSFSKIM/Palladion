# In which primaries light is worked out: is sRGB seen? (C9, 2026-12-25)

Asked by `Palladion-advisor` and `3d-light`. Light is worked out over sRGB's primaries, channel by channel. A product of two colours (a lamp's by a paint's, a paint's by the next paint's) then isn't what the two spectra would give, and the more saturated the two are, the further off it is.

**Answer: yes, it is seen, in an ordinary room as well, and Rec. 2020's primaries take away more than half of it.** The cost is a matrix on what goes in; `film` begins in Rec. 2020 already, so on the way out there is one matrix less and not one more. It should go in with the 52nd, whose new `film` moves every lit picture anyway.

![Rooms: now, Rec. 2020, by wavelength](2026-12-25-p1-c9-primaries-runs/rooms.jpg)

## What was drawn

A closed matte room with two boxes, a ball and two lamps, all the light up to 20 bounces, by a small path tracer of its own ([primaries.py](2026-12-25-p1-c9-primaries-runs/primaries.py); no code of the engine or of the exact renderer). One set of paths carries every way of working at once, so what differs is colour and nothing else. The judge carries 34 bands of 10 nm. A colour that an author writes becomes the smoothest spectrum with that colour (Burns' method), a lamp's relative to daylight; the *polynomial* row is another common way to make a smooth one (Jakob and Hanika), and says how far two honest judges lie apart. Differences are CIEDE2000 after `film`; 1 is about the least that is seen side by side.

| Room, 20 bounces: median, 95th percentile | sRGB | Rec. 2020 | ACEScg | other smooth spectra |
|---|---|---|---|---|
| Ordinary: pale walls, one teal, wood, a warm lamp and daylight | 1.15, 3.5 | 0.41, 1.3 | 0.44, 1.3 | 0.68, 1.2 |
| of its pixels over 2 | 33% | 0 | 0 | 0 |
| The same with a ball of polished gold (its measured index); the ball alone | 3.3 | 1.3 | 1.2 | 1.0 |
| Strong paints, amber and blue lamps | 4.0, 8.6 | 2.7, 6.8 | 2.8, 7.4 | 1.0, 2.1 |
| White room, red and blue lamps on three strong solids | 0.3, 9.5 | 0.5, 4.8 | 0.5, 6.1 | 0.2, 1.3 |
| Neon red and deep blue lamps, green and orange paints | 2.1, 17.7 | 1.7, 21.8 | 1.8, 21.0 | 0.6, 14.0 |
| 12 rooms of measured paints (the colour chart's), 2,900 K and daylight; means over the rooms | 1.13, 3.9 | 1.03, 2.3 | 1.07, 2.4 | 1.01, 2.0 (smoothest) |
| The same in daylight alone | 0.45, 1.1 | 0.59, 1.1 | 0.62, 1.2 | 0.55, 1.0 (smoothest) |

*By bounces, the ordinary room, median and 95th:* sRGB 0.33, 1.8 with one; 0.71, 2.6 with three; 1.15, 3.5 with twenty. Rec. 2020 0.05, 1.0; 0.21, 1.2; 0.41, 1.3. So the first product already parts them: a warm lamp on a paint, with no light thrown back at all.

*One product by itself* ([products.py](2026-12-25-p1-c9-primaries-runs/products.py)), 18 measured paints in a lamp of 2,900 K: sRGB 3.6 in the median and 6.8 at the 95th percentile, Rec. 2020 1.5 and 3.0, ACEScg 1.5 and 3.1. Two paints in daylight: 2.0 and 10.7, 1.5 and 5.0, 1.4 and 5.9.

## Which paints

Teal, green, yellow and wood most: in the ordinary room the teal wall is off by 3.1, the green ball 2.9, the yellow box 2.9, the floor 1.9, pale walls 0.8. In sRGB a teal under warm light turns into a poster's teal: its red share is near 0, and red light then finds nothing to return. The same wall has 1.2 in Rec. 2020.

## What it can't settle

- **A nearly pure lamp on its opposite paint** (red neon on green) has no answer in three numbers: two smooth spectra of the same colours differ by 12 to 14 there, as much as either set of primaries does.
- **What a lamp really is matters more than the primaries.** The ordinary room with white lamps made of three narrow diodes in place of smooth ones: 6.6 in the median. An author who writes a colour hasn't said which, and the smooth one is the expected.
- Rec. 2020 and ACEScg differ by less than 0.2 in nearly every row. Rec. 2020 has daylight as its white, as sRGB has, so grey stays grey with no adaptation.

A first run of the chart's rooms had daylight made of narrow diodes and seemed to favour sRGB; the table's rows have smooth daylight.

## In a real scene

`classroom`, frame 300, drawn exactly in both primaries (480 by 270, neighbours in the mirror, 1 code): 0.10 in the median, 0.46 at the 95th percentile, 0.77 at the most, half a code RMS. **Nobody sees it there:** daylight, pale walls and wood. So the change shows where a coloured lamp meets a strong paint, and not in every lit picture. For comparison, the new `film` moves the same picture by up to 2.3.
