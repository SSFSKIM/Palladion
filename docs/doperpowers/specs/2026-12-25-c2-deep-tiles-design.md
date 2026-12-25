# Deep tiles: a tile's work goes by what can be seen in it (C2, on N5's front passes)

2026-12-25, `C2-shapes-svg`. Status: draft, asked for by `palladion-architecture-design`; `Palladion-advisor` holds the design it changes (`2026-12-22-c12-n5-2d-function-design.md`).

## Why

Illustrator and Inkscape write a soft shadow or a shaded cheek as a **blend**: hundreds or thousands of shapes, each a little smaller and on top of the last. So a better drawing has deeper tiles. Today one tile that lies in the boxes of more than 512 draws makes the front passes refuse the step, and the CPU draws every pixel of the frame. Nothing says so.

Measured on a diagram of a limpet from Wikimedia Commons (14,698 draws, 2,308 groups; an encode of 540 frames at 1080p takes 100 s with an idle card):

| One step | 1080p, frame 120 | 4K, frame 120 |
|---|---|---|
| Tiles of the draws' boxes ("path tiles", 24 bytes each) | 8.87 M | 33.9 M |
| Deepest tile, by boxes | 6,292 | 6,271 |
| Tiles over 512, of all | 3,108 of 8,160 | 12,145 of 32,400 |
| Processor time a frame now | 3.3–4.6 s | not timed; the encode takes three times as long |
| **Tiles of a draw in which any of it can be seen** | **0.64 M** | **1.43 M** |
| Deepest tile, by what can be seen | 2,426 | 1,479 |
| Tiles over 512 | 286 | 370 |

An ordinary drawing gains too: `Anime_Girl` (842 draws) goes from 221,000 path tiles to 92,000 and from 96 draws in its deepest tile to 51.

The two last rows are why leaving out what is hidden is not enough alone. Where a blend converges, thousands of outlines run through the same 16 pixels, and many through the same pixel. Every one of them has an edge there that the function counts.

## What must be true

1. **The work follows what can be seen.** What an opaque draw covers in a tile takes no path tile, no segment and no entry there. A draw hidden everywhere isn't read.
2. **No depth sends a step to the CPU.** Not the draws of a tile, nor the steps of its folded list, nor the segments that pass through it.
3. **The same bytes and ids** as the CPU's records, on every step. The choice is one of speed, so it is in no key.
4. **An ordinary frame is not slower.**
5. **A frame that leaves the card says so, once**, with why, how many steps and how many draws.

## The host finds what can be seen

`bin::build` already bounds every draw on the host, so it can also find, before anything is stored, which tiles of which draw are worth a path tile. It is one walk over the draws **from the topmost down**, with one bit a tile for "covered from here up".

For a draw, on the tiles of its box:

- **Edge**: the tiles that a chord of it can meet. A verb marks the tiles of its control points' hull and the margin that `Summary::verb` proves today; a long line row by row, a long curve by halves.
- **Inside**: of the others, those whose winding is not zero, or odd. No chord meets such a tile, so its winding is that of its middle, and a verb changes it only where its two ends lie on different sides of the row's middle line, on the tiles right of its marks. So no chord is computed. (Chord and curve lie in the same convex box for every parameter, so one can be drawn over into the other without crossing the tile.)
- **Seen**: (edge or inside), less what is covered, less what its clips miss.
- An opaque draw then covers its inside tiles for all below it.

Groups, by folding's own rules (`groups.h`), so that nothing goes which folding would have kept:

- Each isolated group is a level with a cover of its own, which begins as that of the level it lies in. Its cover is handed down when the group ends only if it is unmasked, normal and of opacity 1.
- A mask is a level of its own, and its cover is never handed on.
- A draw covers only where every clip around it holds the whole tile.
- A clip is kept in the tiles where something of its group is seen, those it holds whole included: for folding a missing clip means that the group is not there.

**It errs on one side only.** An edge tile too many costs a little time. A tile is called covered only when it is proven, and the kernels go on cutting exactly where they do today, so what the host leaves out is a part of what they would have cut. That is the whole argument for equal bytes. It is held by a test that builds each scene with and without the walk and compares the records, the ids and the picture.

**What it costs**, one thread on `palladion-eng6`, unoptimized: 31 ms for the limpet at 1080p, 58 ms at 4K, 2.3 ms for `Anime_Girl`. `bin::build` takes 52 and 87 ms for the limpet now. It is a prototype, and it walks each verb by itself where `near8` takes eight groups at once.

**When it runs:** where the boxes' tiles alone come to more than a set number of times the frame's, or break a limit. The number is found by timing. Both ways give the same bytes, so it can be moved at any time.

## The passes take rows of runs, not boxes

A path tile is addressed today by its place in the draw's box. In a step with the walk, a draw has a list of **runs** instead: for each row of tiles, the stretches of it that can be seen. The limpet's have 1.003 runs a row; a vignette of nested shapes has two, with a wide hidden middle, which is why it is not one stretch a row.

- The host writes them (`x0`, `x1`, first path tile), about 300,000 for the limpet, 3.6 MB a frame.
- P0 and P1 take the numbers of path tiles and rows from the host.
- P2 and P5 look for a chord's tile among its row's runs. What a chord adds to the winding goes to the first path tile at or right of it, over a gap too, as it now goes to the box's first column.
- P3 carries the winding from one run of a row to the next.
- P4 is unchanged.

These are a second form of the same kernels. A step without the walk runs those of today, so its speed cannot change.

Every promise is then smaller for the same reason: path tiles, entries, segments, and of a folding step the covers, pixels, heads and chunks. For the limpet at 1080p that is about 0.64 M × 24 bytes and at most 3.2 M segments of 16 bytes, against a limit of 128 MB.

## Tiles of any depth

A step with the walk is always laid out for folding (`build`'s `fold`), so there is one road for a deep tile and not two.

- **`foldTiles`** takes a tile of up to 64 entries, and **`foldDeep`** up to 512, both as now.
- **`foldAny`** is a third form of the same file for the rest. Its arrays lie in `work`, in room that the host has proven by the tile's own bound, and its numbers have whole words where the other two pack ten bits. It puts the entries in order by a bit for each draw of the step (at most 65,536: 8 KB that a group shares) and the count of bits before each, so ordering costs one pass over the entries and not their square.
- **What it leaves is always held.** A deep tile then never comes to P6. The cover passes take each path in each tile by itself, and the records' kernels walk the entries in batches, so the number of draws and the segments of the tile bound neither. `kMostTileSegments` applies to what P6 may get, and what remains is a limit on *one path's* segments in one tile.

A dispatch must still end before the driver gives up on it. The costs of the composite's dispatches count the entries, as the CPU's records do now, and are cut by them.

## Too much for the memory

The limits that then remain are of memory: 128 MB of work, 65,536 draws that can be seen, 512 MB of covers. A frame of translucent shapes, where all can be seen, may still meet them. Such a step is to be drawn in **windows**: bands of tiles, each bounded, built and drawn after the last (`C_WINDOW` draws a part of a step already, for kept layers). A single tile always fits: 65,536 entries take 1.5 MB. It is a later step, built when a real drawing asks for it, and until then the frame is the CPU's, and says so.

## The line that says so

A step that a front member refuses, and that one of the CPU's then draws, is counted with its reason and its draws. The encode's report gets `processor_steps`, `processor_draws` (the most in one) and `processor_why`. The command says it once a render, in the author's words:

> 540 of 540 frames were drawn on the processor, not on the card: too many shapes lie over one another (14,698 shapes; frame 0 first). It is correct, only slow.

A step that the loop leaves to the CPU by choice (few points) is not counted.

## The CPU executor

On the Mac the CPU takes the coverage of every step, and it spends the same seconds on the hidden draws. The walk is written for both: `seen.h` knows nothing of the GPU. Once the passes use it, the CPU executor skips the same tiles.

## Order of work

1. The line, on its own: it is worth having whatever comes after.
2. `seen.h` with its tests: every tile it calls covered against the CPU model's cut, on the fixtures, random groups and the two Commons drawings.
3. The runs in P0–P5, and the promises. Most of the tiles of the limpet are then on the card, but not all of the step.
4. `foldAny`. The limpet is then on the card.
5. The CPU executor.
6. Windows, when a drawing asks.

## Considered and not taken

- **Raising 512.** The path tiles alone would be 213 MB at 1080p and 815 MB at 4K, and the depth has no natural end.
- **Finding the cover on the GPU** (a highest opaque draw for each tile after P3, then counting again). It needs the box's tiles in memory first, which is what doesn't fit, and the host cannot then prove the sizes of what follows: it would take a count read back, or room for the worst case.
- **Slices of the draws**, topmost first. It bounds the memory without the host's walk, but folding needs a tile's whole list, and the number of passes grows with the count.
- **Cutting the boxes to the clips' boxes.** 6,243 instead of 6,265.
- **Drawing a blend as the gradient it stands for.** It would be another picture, and an author may animate its steps.
