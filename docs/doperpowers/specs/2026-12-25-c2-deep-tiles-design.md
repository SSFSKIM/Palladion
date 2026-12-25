# Deep tiles: a tile's work goes by what can be seen in it (C2, on N5's front passes)

2026-12-25, `C2-shapes-svg`. Status: built on `c2/deep-tiles`, asked for by `palladion-architecture-design`; `Palladion-advisor` holds the design it changes (`2026-12-22-c12-n5-2d-function-design.md`).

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

**What it costs**, one thread on `palladion-eng6`, unoptimized: 31 ms for the limpet at 1080p, 58 ms at 4K, 2.3 ms for `Anime_Girl`. `bin::build` takes 52 and 87 ms for the limpet now. That was the prototype. As built, `bin::build` with the walk takes 58–70 ms for the limpet at 1080p and 106–115 ms at 4K, and 4–5 ms for `Anime_Girl` where the boxes' form takes 1.2 ms. It walks each verb by itself where `near8` takes eight groups at once.

**When it runs:** where the boxes' form is refused for any reason, or as good as sure to be: where its tiles come to more than `kDeepFrame` (100) times the frame's. Both ways give the same bytes, so the number can be moved at any time.

**What has to stay true for the bytes to stay equal** (also in `seen.h`):

- "Opaque" is one flag of the draw, which folding, P6 and the walk all read. The host judges no paint by itself, so a gradient with one clear stop, a picture with one clear pixel and a shape that multiplies hide nothing.
- A mask's level begins with the cover of the level that its group lies in, as its content's does: both are hidden together, and folding never sees one without the other.
- A step is one moment of the shutter, and nothing in a step reads the picture of a group beyond its own pixel. What spreads (a shadow, a glow, a blur) is a picture made before the step and is here a paint like any other, so a cover above never has to be kept for what it hides.

## The passes take rows of runs, not boxes

A path tile is addressed today by its place in the draw's box. In a step with the walk, a draw has a list of **runs** instead: for each row of tiles, the stretches of it that can be seen. The limpet's have 1.003 runs a row; a vignette of nested shapes has two, with a wide hidden middle, which is why it is not one stretch a row.

- The host writes them (`x0`, `x1`, first path tile), about 300,000 for the limpet, 3.6 MB a frame.
- P0 and P1 take the numbers of path tiles and rows from the host.
- P2 and P5 look for a chord's tile among its row's runs. What a chord adds to the winding goes to the first path tile at or right of it, over a gap too, as it now goes to the box's first column.
- P3 carries the winding from one run of a row to the next.
- P4 is unchanged.

These are a second form of the same kernels, made from one source. A step without the walk runs those of today, so its speed cannot change. One form would be less to keep, and was to take over if ordinary frames lost less than about 3 % by it on the L4; they lose far more (see Measured).

Every promise is then smaller for the same reason: path tiles, entries, segments, and of a folding step the covers, pixels, heads and chunks. For the limpet at 1080p that is about 0.64 M × 24 bytes and at most 3.2 M segments of 16 bytes, against a limit of 128 MB.

## Tiles of any depth

A step with the walk is always laid out for folding (`build`'s `fold`), so there is one road for a deep tile and not two.

- **`foldTiles`** takes a tile of up to 64 entries, and **`foldDeep`** up to 512, both as now.
- **`foldAny`** is a third form of the same file for the rest. Its arrays lie in `work`, in room that the host has proven by the tile's own bound, and its numbers have whole words where the other two pack ten bits. It puts the entries in order by a bit for each draw of the step (at most 65,536: 8 KB that a group shares) and the count of bits before each, so ordering costs one pass over the entries and not their square.
- **What it leaves is always held.** A deep tile then never comes to P6. The cover passes take each path in each tile by itself, and the records' kernels walk the entries in batches, so the number of draws and the segments of the tile bound neither. `kMostTileSegments` applies to what P6 may get, and what remains is a limit on *one path's* segments in one tile.

A dispatch must still end before the driver gives up on it. The costs of the composite's dispatches count the entries, as the CPU's records do now, and are cut by them.

## The covers' memory

A held tile keeps, for each path that has an edge in it, the pixels that the edge touches and their coverage, then the levels' records in chunks. What the host can prove of that is far more than what is used, because it can only take each edge's box: for the limpet at 1080p 421 M words, of which the card used 33 M.

So a deep step's cover room is an **estimate** that the card checks. The first frame gets 24 pixels a cover and 64 words a layer. The passes count what they would have taken, whether or not there was room, and never write past it. The report brings the counts back; the runtime's `capacities` learn from them, and a frame that had too little is drawn again with what it asked for. No picture leaves before the counts are read.

| Limpet | proven | first guess | used |
|---|---|---|---|
| 1080p: pixels, chunk words | 63 M, 190 M | 17.1 M, 45.1 M | 9.9 M, 22.6 M |
| 4K | | 35.6 M, 94 M | 21.8 M, 50.6 M |

Neither needed a second drawing. A step that is a picture for other passes (a layer, a card) keeps the proven room, since nothing there can ask again.

A value tile that is held gets a record of its own at the start of such a step, because the levels' kernel never comes to it when the room is passed, and later passes of the frame read the record before anyone knows.

## Too much for the memory

The limits that then remain are of memory: 128 MB of work, 65,536 draws that can be seen, 512 MB of covers for what is proven and 1 GB where it is an estimate. A frame of translucent shapes, where all can be seen, may still meet them. Such a step is to be drawn in **windows**: bands of tiles, each bounded, built and drawn after the last (`C_WINDOW` draws a part of a step already, for kept layers). A single tile always fits: 65,536 entries take 1.5 MB. Each window begins with the tiles outside it counted as covered, which the walk already does for `C_WINDOW`, so a window costs only what is seen in it. It is a later step, built when a real drawing asks for it, and until then the frame is the CPU's, and says so.

## The line that says so

It went ahead on its own branch (`c2/off-the-card`, #1026). A frame with a step that the front passes refuse is counted with its reason and its draws. The encode's report has `processor_frames`, `processor_draws` (the most in one) and `processor_why`, and the command says it once a render, in the author's words:

> 540 of 540 frames were drawn on the processor, not on the graphics card: too many shapes lie over one another in one place (14698 shapes). The picture is correct, only slow to make.

A step that the loop leaves to the CPU by choice (few points) is not counted.

## The CPU executor

On the Mac the CPU takes the coverage of every step. This section said that it spends its seconds on the hidden draws, and that it should skip the walk's tiles. **Measured, it doesn't, so the walk isn't used there.** Its tiles have cut their lists by folding's rules since groups came, so a hidden draw costs it only its segments by tile and an entry in the lists. One frame of the limpet at 1080p, one thread of `palladion-eng6`, 1,084 ms:

| Phase | ms | what a hidden draw costs there |
|---|---|---|
| segments by tile, of all draws | 72 | its share |
| lists by tile | 17 | its share |
| tiles: folding, keys, coverage | 922 | folding's pass over the entries, about 1 % |
| packing | 36 | nothing |

So all of it is under a tenth, and the walk itself would take a third to a half of that. At 4K it is 5 %.

The time goes to edges that are in the record: 493,000 of them, a shape in a tile each, with 15 million pairs of edge and pixel row and 9.6 million sample masks. Of the touched pixels in tiles with groups only 6 % lie under an opaque draw at 1080p, because the outlines of a blend are less than a pixel apart; at 4K it is 43 %. A record that dropped a draw's pixels where an opaque one above holds them would save that much and no more, for the CPU and for P6 alike, and it would be another record.

What was done is to make an edge cheaper (`c2/cpu-seen`): one tile's edge is divided once and stepped from row to row, an edge's side tests for the pixels of a row share their products, and windings are counted in binary, a word for a digit of all 64 samples. The bytes, ids and keys are the same. The limpet takes 20 % less at 1080p and 16 % less at 4K, `Anime_Girl` 7 %, and the 1080p frames of the reference videos 1–3 % (at 4K the busy host hid the difference). `pld-n5-cpu-times` measures it, with a digest of all that is written.

## Measured

One L4 with nobody beside it, the head `4a9dde6e49`, medians. "Boxes" is the form without the walk, "walk" the one with it. The host's numbers are one thread's, for one step.

| Step | tiles of paths, boxes / walk | card, boxes / walk | host, boxes / walk |
|---|---|---|---|
| `linearity_native@1203`, 1080p | 173 / 139 | 78 / 97 us | 0.26 / 0.51 ms |
| `linearity_native@2163`, 1080p | 933 / 571 | 119 / 166 us | 0.16 / 0.47 ms |
| the same, 4K | 2,872 / 1,391 | 219 / 316 us | 1.1 / 1.9 ms |
| `recap_native@604`, 1080p | 1,291 / 1,067 | 124 / 146 us | 0.35 / 1.8 ms |
| `Anime_Girl`, 1080p | 209,503 / 87,203 | 1.78 / 1.78 ms | 3.4 / 10.1 ms |
| the same, 4K | 797,054 / 302,322 | 4.48 / 4.50 ms | 5.3 / 18.0 ms |
| the limpet, 1080p | refused / 619,958 | – / 39.6 ms | – / 159 ms |
| the same, 4K | refused / 1,381,095 | – / 57.4 ms | – / 266 ms |

- **The limpet's film** (540 frames at 1080p, 421 of them drawn) is encoded in **21.4 s**, 100 s before, and no frame leaves the card. `Anime_Girl`'s takes 5.3 s.
- **Two forms stay.** The walk's kernels take 17 to 44 % longer on ordinary frames, far over the 3 % at which one form was to do for both.
- **The walk is for what doesn't fit, not for speed.** At 26 boxes a tile (`Anime_Girl`) finding a run costs the card what the fewer tiles save, and the host takes three times as long. So `kDeepFrame` went from 24 to 100, where the boxes' form is all but sure to be refused for its depth.
- **What the limpet's 40 ms on the card are:** 24 ms the levels, 5 ms the folding, 4 ms the covers, 3 ms the laying out, 2 ms its pixels. The same step from the processor's records takes 19 ms, because they hold only what each level uses; that is where the next gain on the card lies (item 5).

## Order of work

1. The line that says so. **Done**, #1026.
2. `seen.h` and its test: 600 random group scenes against the records that the oracle folds. **Done.**
3. The runs in P0–P5, `foldAny`, and the covers' estimated room. **Done.** Together they put the limpet on the card at 1080p and 4K; none does it alone.
4. The CPU executor. **Done** another way: its time isn't in hidden draws (above).
5. Estimated room for ordinary folding steps too: they also use a fraction of what is proven.
6. Windows, when a drawing asks.

## Considered and not taken

- **Raising 512.** The path tiles alone would be 213 MB at 1080p and 815 MB at 4K, and the depth has no natural end.
- **Finding the cover on the GPU** (a highest opaque draw for each tile after P3, then counting again). It needs the box's tiles in memory first, which is what doesn't fit, and the host cannot then prove the sizes of what follows: it would take a count read back, or room for the worst case.
- **Slices of the draws**, topmost first. It bounds the memory without the host's walk, but folding needs a tile's whole list, and the number of passes grows with the count.
- **Cutting the boxes to the clips' boxes.** 6,243 instead of 6,265.
- **Drawing a blend as the gradient it stands for.** It would be another picture, and an author may animate its steps.
