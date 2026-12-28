# Fine things: a body made of very many thin things

26 to 28 December 2026. Hair, fur, grass, a fir twig, the barbs of a feather, moss and the pile of a carpet are cases of one primitive, which is in the engine as `P.Strands` and
`P.Fur` ([the guide's section](../../authoring.md#hair-fur-grass-a-carpet)). This page says what it is, what was measured and against what, what it opens, and where it ends.

@@PICTURES

## What it is

A **body** is strands: rows of points with a width and a colour. They stand in no order, so the first part of them is always an even thinning of all. Everything else follows from
the strands, and lies in the body's own space, so a body that is moved or turned keeps it. It is one structure from close by to far away: strands say where the detail is, cells say
what light does in the depth, and what is drawn is always strands.

1. **Once for a body** (`engine.strands.body`, 3 to 4 s on an L4, kept). Cells, 88 along the longest side, hold how much of the strands there is by direction, their colour, which way
   their tips lie, and what is solid under them. Every point of a strand keeps what is near it: how much of the light from any direction comes through the next two cells, found by
   short rays. And every cell keeps its **answers**: what a light of 1 from each of 48 directions becomes there once it has gone round from strand to strand until nothing more comes.
   So no frame solves anything, whatever its lamps do.
2. **For each frame, the light** (`engine.strands`). Of the cells that somebody sees: each lamp and the sky mix the answers of the directions they come from. How much of a lamp's own light
   reaches a cell is read from a picture taken from the lamp (`engine.strands.shade`), which is kept while lamps and body stand still, and from two or four rays past the other things of the scene.
3. **For each frame, the strands.** Of thin strands only so many are drawn as are .2 pixels wide together, each wider by what it stands for; of what lies so deep in the coat that less than a
   fifth of its light comes out, fewer again. Light is worked out for each point of a strand: the lobes of Chiang's model, through what is near, and the light of the cells.
4. **The picture** (`engine.strands.tiles`, `.drawn`). Pieces go into tiles of 8 pixels, are put in order by distance there, and each pixel lays them one behind the other, by the exact share
   of it that each covers in each quarter of the shutter, until it is full.
5. **What stands beside them** (`engine.strands.shares`, `.around`). Skin and ground have the strands' shade, the light that comes through, and what the strands send on.

A frame without strands has none of these nodes, and its kernels are the ones it had.
