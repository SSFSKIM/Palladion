# Clouds: what they are made of, and light in them

> Study of `C12-densities`, 2026-12-25, for [light and mist in the air](../../specs/2026-12-24-c12-densities-design.md). `clouds.cpp` beside this page is all of it: a walk as the GPU does it, and a path tracer that follows each ray of light to its end, over one and the same cloud. Build with `clang++ -O3 -march=native -ffast-math -std=c++23`; `clouds ref <scene> out.bin 480 6000` traces, `clouds walk <scene> out.bin 480 4` walks, `clouds cmp out.ppm ref.bin walk.bin` compares. Judged beside photographs of NASA's (KSC-2014-3582 for a sun behind clouds, KSC-00pp0888 for one in front).

## The form

- **Depth below the balls' common surface, in metres,** and not a sum of soft balls: billows are eaten into it to a depth that goes with their own size, whatever the balls' size. With a sum that is full at once under the surface the noise only scratched a thin skin, and one saw balls.
- Two looks into one tile of noise (128 a side, round lumps by the square of the distance to the nearest point, three octaves; and the same swirled, for torn threads): billows of the largest size eat .8 of it, those 6.13 times finer .16, and it comes to its whole thickness over .08.
- **A billow has to be thick for light** (optical depth 10 to 30), else a cloud is fog with a soft outline. .2 a metre for a cloud of 1 km with billows of 110 m.
- What is finer than a pixel fades to its mean *and* makes the edge softer by .13 of its depth. With the mean alone the cover at edges was off by .09 to .34, so a cloud would shrink as the camera goes back; now by .02 or less, also at three times the pixel.

## The light

Droplets throw light nearly straight on (mean cosine .84). What is right, and what each part is for, as rms in codes of 255 against traced paths:

1. *Few throws, from the sun to the eye:* by the optical depth `t` on both ways together and the angle, a table once and for all: the moments of the droplet's lobe, each left by `exp(−t (1 − m))`, and every path counted once (`1 / t`). It is exact looking into the sun and for one throw. With the way to the sun alone in it a cloud lit from the side was 20 codes off; with both 11.
2. *Many throws:* as light that each throw sends anywhere, with throws `1 − .84` as frequent. A grid of twice the cell of the shape's.
3. *How that light gets about:* it spreads as heat does, on a grid half as fine; then each place looks round along 14 lines, three times over. Spread alone is 10 codes off and flat, since near a surface light comes from what one sees; one look 5.9, two 4.0 (with a lobe that sends light anywhere, where nothing else is left to be wrong). This gives the billows their relief.
4. *A colour that isn't white* takes light at every throw, by channel; a table for white serves with a factor.

| Scene | rms | mean | 99 of 100 under |
|---|---|---|---|
| heap cloud of 1 km, sun behind it | 6.3 | −2.6 | 17.5 |
| the same, sun from the side | 5.9 | −.9 | 16.4 |
| the same, sun in front | 5.8 | −1.2 | 15.3 |
| the same, sun 4 degrees up, dusk | 6.5 | 2 | 21.9 |
| a deck of clouds from just above it, low sun ahead | 8.0 | −1 | 23.4 |
| a storm 40 km wide with an anvil, from 60 km | 9.7 | 2.5 | 32.6 |
| a small cloud of four balls, as in a cartoon | 7 to 9 | −1 | 22 |
| dark smoke that rises and leans | 6.4 | −.5 | 18.7 |

Only the first was looked at while the parts were chosen; the last four were written when the form stood, and drawn as they came. The structure is the traced picture's in all of them.

What it takes: the grid of light half as fine (3 cells a side in place of 2) costs 2 to 4 codes; the spread on a grid half as fine and three looks .7 in place of the full one and two; 10 directions in place of 14 .5. Steps of a pixel's width or of the finest noise's texel: four times finer changes nothing (.1). Five looks toward the sun close by, then the grid: 20 change nothing. A deck of clouds from close by asks 120 steps a line, everything else 5 to 20.
