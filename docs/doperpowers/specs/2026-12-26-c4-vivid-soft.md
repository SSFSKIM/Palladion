# The looks `vivid` and `soft`

> **Parent:** [C4's plan](../plans/2026-12-05-p1-c4-frame-pipeline.md). In the form of [the look `film`, version 2](2026-12-25-c4-film-look.md), whose words, matrices and curve this page uses.

**Names of these versions:** `vivid-1` and `soft-1`. The engine has both on every output, PQ included.

- **`vivid`:** a surface in white light keeps the colour it was given. Khronos's PBR Neutral, [by its specification](https://github.com/KhronosGroup/ToneMapping/tree/main/PBR_Neutral), with the display's brightest in the place of its white.
- **`soft`:** low contrast, and lights that fade to white. AgX without `film`'s contrast and saturation, and without what `film` does to keep a strong colour.

This page alone defines them. [`vivid_soft.py`](../../../tests/reference/vivid_soft.py), written from this page and the film look's, gives its numbers again.

## In and out

- **In:** a colour of light `L`, linear, over the primaries of Rec. 2020, exposed. A channel may be below 0 or far above 1.
- **`P`:** the brightest that is shown, in multiples of white: 1 on an ordinary screen (sRGB, Rec.709, Display P3), 1000 / 203 on PQ, and 100 for what [bloom starts from](2026-12-26-c4-finish.md).
- **Out:** light to be shown, linear, 1 is white, over the primaries of sRGB, every channel in 0 to `P`. Both looks stay inside sRGB on every output, PQ and Display P3 too.

`A` (light over sRGB's primaries to Rec. 2020's), `I` and `O` (AgX's inset and outset) are the matrices on the film look's page.

## `vivid(L, P)`

    c = max(A^-1 L, 0)                        each channel
    n = smallest channel of c
    c = c - (n - 6.25 n^2)  where n < 0.08,   c - 0.04  elsewhere
    top = largest channel of c
    where top < 0.76:  vivid = c

    elsewhere:  d = P - 0.76
                to = P - d^2 / (top + d - 0.76)
                g = 1 / (0.15 (top - to) + 1)
                vivid = g (to / top) c + (1 - g) to

Then each channel is held to 0 to `P`. All below 0.76 is the same for every `P`.

## `soft(L, P)`

`low(x)`, its curve for one channel on an ordinary screen, from light to light. The polynomial is `film`'s; the range starts 0.495078 stops higher, and there is no power of 1.2:

    t = clamp((log2(x) + 12.47393) / 16.499999, 0, 1)
    p = 0.002857 + t (-0.1718 + t (4.361 + t (-28.72 + t (92.06 + t (-126.7 + t (78.01 + t (-17.86)))))))
    low(x) = max(p, 0) ^ 2.2

For a brighter screen it goes on above a middle grey as `film`'s does, by the same rule with this curve's own numbers:

    y0 = low(0.18)                       0.2148481926
    s0 = d ln(low(x)) / d ln(x) at 0.18  0.7927588232
    z = (x / 0.18) ^ (s0 / (1 - y0 / P))
    C(x, P) = low(x)                       for P = 1, and for x <= 0.18 at every P
    C(x, P) = P z / (z + P / y0 - 1)       for P > 1 and x > 0.18

And then:

    x = max(I max(L, 0), 1e-10)
    w = max(O^-1 C(x, P)^(1 / 2.2), 0)     each channel to the power
    soft = clamp(A^-1 (w ^ 2.2), 0, P)

**On an ordinary screen the engine reads `p` from a table** in frames that are composed by the view transform `AgX` of [`agx.ocio`](../../../cpp/render/frame/colour/agx.ocio): [`agx_contrast.spi1d`](../../../cpp/render/frame/colour/agx_contrast.spi1d), the polynomial's values at `t = i / 4095` for `i` from 0 to 4095, read by a straight line between two neighbours. It lies within 0.000001 of the polynomial. The formula is the definition.

## Numbers

Outputs are rounded to six places. The colours are the film look's, named there.

*Table vivid*

| | in: over Rec. 2020's | `P` = 1 | `P` = 1000 / 203 | `P` = 100 |
|---|---|---|---|---|
| black | 0.00000000 0.00000000 0.00000000 | 0.000000 0.000000 0.000000 | 0.000000 0.000000 0.000000 | 0.000000 0.000000 0.000000 |
| grey card | 0.18000000 0.18000000 0.18000000 | 0.140000 0.140000 0.140000 | 0.140000 0.140000 0.140000 | 0.140000 0.140000 0.140000 |
| white surface | 1.00000000 1.00000000 1.00000000 | 0.869091 0.869091 0.869091 | 0.950839 0.950839 0.950839 | 0.959598 0.959598 0.959598 |
| white lamp | 16.00000000 16.00000000 16.00000000 | 0.996269 0.996269 0.996269 | 4.029880 4.029880 4.029880 | 13.941125 13.941125 13.941125 |
| skin in daylight | 0.43369755 0.31406517 0.21404659 | 0.480000 0.260000 0.160000 | 0.480000 0.260000 0.160000 | 0.480000 0.260000 0.160000 |
| face by a candle | 0.43766237 0.20748695 0.06597905 | 0.567656 0.147656 0.012656 | 0.567656 0.147656 0.012656 | 0.567656 0.147656 0.012656 |
| scarlet | 0.62889340 0.10472421 0.03749605 | 0.869831 0.031980 0.014154 | 0.953113 0.023589 0.003812 | 0.962088 0.022548 0.002558 |
| blood red, lit twice | 1.14007177 0.15218858 0.05005689 | 0.954376 0.111405 0.106643 | 1.581000 0.057146 0.048536 | 1.772072 0.015175 0.005249 |
| sRGB red | 0.62740390 0.06909729 0.01639144 | 0.880000 0.015560 0.015560 | 0.986927 0.001931 0.001931 | 0.999421 0.000087 0.000087 |
| orange | 0.70972466 0.29898239 0.03839477 | 0.880000 0.231670 0.015560 | 0.986927 0.248180 0.001931 | 0.999421 0.249920 0.000087 |
| yellow-green | 0.77279707 0.96904473 0.18904684 | 0.601154 0.869091 0.065279 | 0.654109 0.950839 0.060651 | 0.659742 0.959598 0.060029 |
| sRGB green | 0.32928304 0.91954040 0.08801331 | 0.015560 0.880000 0.015560 | 0.001931 0.986927 0.001931 | 0.000087 0.999421 0.000087 |
| cyan | 0.30673950 0.74699463 0.96600590 | 0.015560 0.707112 0.880000 | 0.001931 0.789928 0.986927 | 0.000087 0.799554 0.999421 |
| sRGB blue | 0.04331307 0.01136232 0.89559525 | 0.015560 0.015560 0.880000 | 0.001931 0.001931 0.986927 | 0.000087 0.000087 0.999421 |
| blue lamp | 0.47572477 0.31711600 7.18719653 | 0.509523 0.519275 0.992258 | 1.390930 1.431498 3.399072 | 0.543767 0.683751 7.472965 |
| magenta | 0.65772304 0.07705091 0.64330812 | 0.880000 0.015560 0.620668 | 0.986927 0.001931 0.691429 | 0.999421 0.000087 0.699621 |
| flame | 29.15583496 13.82678210 3.95080538 | 0.998540 0.896311 0.861626 | 4.525877 4.023704 3.853324 | 28.860318 21.272023 18.697422 |
| Rec. 2020 red | 1 0 0 | 0.949495 0.091504 0.091504 | 1.500446 0.035176 0.035176 | 1.652394 0.002005 0.002005 |
| neon red, bright | 6 0.06 0.02 | 0.993876 0.569116 0.569116 | 3.624277 1.761176 1.761176 | 9.151185 0.953085 0.953085 |
| Rec. 2020 green | 0 1 0 | 0.029819 0.906021 0.029819 | 0.005042 1.102264 0.005042 | 0.000237 1.131504 0.000237 |
| teal wall, warm lamp | 0.05 0.3 0.16 | 0.000000 0.332307 0.147916 | 0.000000 0.332307 0.147916 | 0.000000 0.332307 0.147916 |
| deep cyan | 0 0.7 0.9 | 0.009556 0.724343 0.861689 | 0.000998 0.779662 0.929282 | 0.000044 0.785260 0.936138 |
| Rec. 2020 blue | 0 0 1 | 0.028228 0.028228 0.903796 | 0.004631 0.004631 1.090290 | 0.000217 0.000217 1.117438 |
| a channel below 0 | -0.05 0.4 0.1 | 0.000000 0.458553 0.072549 | 0.000000 0.458553 0.072549 | 0.000000 0.458553 0.072549 |

*Table soft*

| | in: over Rec. 2020's | `P` = 1 | `P` = 1000 / 203 | `P` = 100 |
|---|---|---|---|---|
| black | 0.00000000 0.00000000 0.00000000 | 0.000003 0.000003 0.000003 | 0.000003 0.000003 0.000003 | 0.000003 0.000003 0.000003 |
| grey card | 0.18000000 0.18000000 0.18000000 | 0.214848 0.214848 0.214848 | 0.214848 0.214848 0.214848 | 0.214848 0.214848 0.214848 |
| white surface | 1.00000000 1.00000000 1.00000000 | 0.582921 0.582921 0.582921 | 0.782806 0.782806 0.782806 | 0.833853 0.833853 0.833853 |
| white lamp | 16.00000000 16.00000000 16.00000000 | 0.960364 0.960364 0.960364 | 3.216318 3.216318 3.216318 | 7.071435 7.071435 7.071435 |
| skin in daylight | 0.43369755 0.31406517 0.21404659 | 0.437098 0.310410 0.243919 | 0.485434 0.318330 0.241432 | 0.493276 0.319300 0.240964 |
| face by a candle | 0.43766237 0.20748695 0.06597905 | 0.497330 0.224350 0.101546 | 0.550280 0.219002 0.098731 | 0.558562 0.218115 0.098312 |
| scarlet | 0.62889340 0.10472421 0.03749605 | 0.690155 0.143136 0.090674 | 0.820133 0.127657 0.085408 | 0.843942 0.124877 0.084482 |
| blood red, lit twice | 1.14007177 0.15218858 0.05005689 | 0.874107 0.220179 0.153364 | 1.267306 0.180451 0.135065 | 1.368475 0.169767 0.130941 |
| sRGB red | 0.62740390 0.06909729 0.01639144 | 0.716450 0.107073 0.067073 | 0.843847 0.092465 0.062427 | 0.867053 0.089852 0.061614 |
| orange | 0.70972466 0.29898239 0.03839477 | 0.642331 0.292927 0.098323 | 0.807402 0.287385 0.088534 | 0.840818 0.285355 0.086821 |
| yellow-green | 0.77279707 0.96904473 0.18904684 | 0.517415 0.564229 0.243778 | 0.629234 0.735011 0.214319 | 0.651604 0.775707 0.206658 |
| sRGB green | 0.32928304 0.91954040 0.08801331 | 0.236848 0.577782 0.131942 | 0.176239 0.739255 0.107120 | 0.160298 0.774956 0.102023 |
| cyan | 0.30673950 0.74699463 0.96600590 | 0.221270 0.546207 0.599396 | 0.158644 0.682706 0.801173 | 0.142537 0.711743 0.850325 |
| sRGB blue | 0.04331307 0.01136232 0.89559525 | 0.034429 0.135932 0.721703 | 0.021424 0.133618 0.910718 | 0.018641 0.133134 0.951322 |
| blue lamp | 0.47572477 0.31711600 7.18719653 | 0.431909 0.602638 1.000000 | 0.367029 0.812410 2.983999 | 0.255434 0.853378 4.718415 |
| magenta | 0.65772304 0.07705091 0.64330812 | 0.656337 0.181137 0.521601 | 0.803603 0.161429 0.621440 | 0.831931 0.157660 0.640644 |
| flame | 29.15583496 13.82678210 3.95080538 | 0.968090 0.958160 0.902612 | 4.205839 3.024877 2.146975 | 13.915954 5.814789 2.695087 |
| Rec. 2020 red | 1 0 0 | 0.929329 0.078202 0.093073 | 1.245110 0.044384 0.081537 | 1.318989 0.036712 0.079035 |
| neon red, bright | 6 0.06 0.02 | 1.000000 0.460646 0.432109 | 3.481796 0.364282 0.413248 | 5.299454 0.207056 0.361488 |
| Rec. 2020 green | 0 1 0 | 0.000000 0.680352 0.015903 | 0.000000 0.861587 0.000000 | 0.000000 0.901278 0.000000 |
| teal wall, warm lamp | 0.05 0.3 0.16 | 0.000000 0.338461 0.192053 | 0.000000 0.343617 0.191222 | 0.000000 0.344272 0.191117 |
| deep cyan | 0 0.7 0.9 | 0.000000 0.589593 0.626167 | 0.000000 0.705899 0.805535 | 0.000000 0.728605 0.846124 |
| Rec. 2020 blue | 0 0 1 | 0.000000 0.144666 0.786160 | 0.000000 0.141827 1.018870 | 0.000000 0.141201 1.071820 |
| a channel below 0 | -0.05 0.4 0.1 | 0.000000 0.429939 0.121696 | 0.000000 0.447022 0.119263 | 0.000000 0.449406 0.118925 |

## How near the engine is

The engine's shaders on software Vulkan and on an L4 over 40,010 colours, from 0.001 to 2,000 times white and every hue, half of them past sRGB (2026-12-26), against `vivid_soft.py`. The larger of the two's largest differences, in codes of 255 by sRGB's curve, which goes on above white:

| | `P` = 1 | `P` = 1000 / 203 | `P` = 100 |
|---|---|---|---|
| `vivid` | 0.001 | 0.001 | 0.008 |
| `soft` | 0.003 (with the table) | 0.007 | 0.067 |
| `film`, by its own page | 0.008 | 0.004 | 0.004 |

`pld_looks_gpu_test` writes the engine's colours (`PALLADION_LOOKS_OUT=FILE`), and `vivid_soft.py judge FILE` compares them.
