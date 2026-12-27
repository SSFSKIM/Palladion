# C5: what glows lights the scene, in the engine

For the 53rd, on `c5/glow`. The form, its proof and its numbers: `spikes/glow/GLOW.md` on `c5/glow-study`. This page is only how it stands in the engine; what isn't marked binding may change with evidence.

**What an author gets.** Whatever gives off light (`emission` × `lights_others`: a solid, a surface, a tube, copies of any) lights the scene as exact light does, with its shadows, still, moving, bending or changing. No word is needed.

## Who carries which light

**[binding] The split is by arrival, not by body, as it is for lamps** (agreed with the holder of the measured fill). This part has the first arrival of every glow at a surface. The fill has what surfaces send on of it. So nothing is counted twice, no body ever changes hands, and none can jump when it begins to move. A still sign gets its shadows too, which the fill's 64 places can't show; in a still scene its light is kept, so it costs little.

- The fill keeps the first arrival as columns of their own beside the sent-on ones. A reader takes the sent-on ones and either this part or those columns, never both. The latter are for `--light quick`, for what a mirrored ray meets, for a device without rays, and for cards until they are asked at places as painted marks are.
- Emission counts with its image, its corners' or its copy's own value, and with opacity. Unlit things and what a lamp `stands_in` give nothing. A double-sided surface gives on both sides, any other on its front. What casts no shadow shines and blocks nothing, itself included. A shader's own glow isn't known away from the picture: it is left out here as in the fill. In the 54th both read it from one table of what surfaces send, by patches of a surface, finer where the glow changes most; shaders, `Matter` and cut faces fill it by their own kernel. So a piece gets its light in one function, `lightOf` in `shaders/glow/pieces.slang`, and nowhere else.
- **Where mirrors meet it.** A polished surface mirrors the body itself, by rays (`mirror.slang`, weight `polished()`, gone at a lobe's width of .25 to .3). This part adds the wide lobe by 1 − that weight, one function for both, so nothing is missing or double between them. Until the wide lobe is in (step 5), the mirrored part goes on reading the fill's columns.

## What is built, and who asks whom

`engine.lit3d` ← **`engine.glow_light`** (a view) ← `engine.surfaces`, **`engine.glow_rays`**, **`engine.glow`** (no view) ← the glowing draws' triangles.

**`engine.glow`**, at the shutter's middle. It is Shared, and its key is the glowing draws, their places and what lies within 2 g of them, so a glow at rest is made once.

| pass | does |
|---|---|
| pieces | each glowing triangle, by the numbers that every kernel fetches triangles by (meshes, formulas, skins, copies alike), cut until no side is longer than g; its emission; its key |
| sort | keys of (which body, by where it stands; where on it in its own frame): radix, 8 bits a pass, equal keys in the triangles' order |
| tree, sums | leaves of g/2, cells of g with a map each, and above them pairs, a node for each shared beginning of keys; sums upward, one length after another, so that every run and device adds in the same order |
| maps | as in the study, but in buffers and not in an atlas: 10 × 10 with a folded border, half floats over the cell's own weight; map directions are the world's, so that bodies that turn add up in larger cells |

- **A body** is all that has kept its place to one another through the film and lies close together (the gap between two boxes at most half the larger's width), so two still signs far apart are two. Its frame is that of the nearest node above that moves (known from the package alone); what bends and each copy is its own body, still things have the world's frame.
- **g**, the side of a cell with a map, is one number for each body and the whole film: the finest power of two with at most 16 k maps over all bodies, from the most area each has. The build finds it from the shapes that the fill gathers, in a field of its own. A formula's area is known only at the build's moments: the largest of them times a margin is taken. Where a frame has more all the same, cells at the bound aren't split further, and nothing is refused. The study's lengths go with it: leaves g/2, the map's blockers g/2, "close by" 4 g.
- **Sizes:** piece 48 bytes, cell 96 + 40, map 1 KB, kept places 2 KB (three numbers of 10 bits each in the cell's box; the study has 6 KB). At the bound about 110 MB; the study's scenes 1 to 80. Places are counted from an anchor, the scene's origin rounded to 1024 m, so that a camera's move doesn't make the maps anew.
- **The sort, the tree and the sums are a part of their own**, `shaders/cells` and `cpp/render/cells`, that knows nothing of light. Its user writes a 64-bit key for each item and says in one Slang module what an item gives, what a cell holds and how two are joined. The part leaves the items' order, the leaves, cells and pairs, and the sums by number, in one order on every device. How it is used stands at the head of `cells.h`. Strands of hair and fur are its second user: a count, a mean direction and a colour instead of light.

**`engine.glow_rays`**: one structure over the shapes that the lamps' have anyway. The 8 bits of a ray's mask tell bodies: one for all that doesn't glow, seven for glowing bodies. A ray leaves out its target's own body, whose hiding is in the maps, so one glow throws another's shadow sharply. More than seven bodies share bits (a crowd). *What is seen where two of them share one:* the shadow that the one throws in the other's light has no sharp edge: it comes from the maps, 8 directions a side, so it is some 20° wide seen from the glow and strong only close behind the one that throws it. The light's sum is right. In a swarm nobody finds it, as each gives a small part; between two large glows of a scene with more than seven bodies it can show. So the seven largest by light get bits of their own, for the whole film, and the rest share.

**`engine.glow_light`**: tile cut → places (1 in 2 × 2 pixels, 8 rays) → widths → rows, columns → read → own rays on the list. It is one more part among the tiles and lists of `c5/shares-by-tile`: tiles of 8 × 8 with the mask of places that are fresh, the cut by 2 × 2 of them. Rays begin at `rayBegins`.
- **It comes to a lit view by the ports of the all-round light**, as one more element of them, told apart by its form (`glow_light.v1`). So no lit view has a kind of its own for glows, and one with neither is as it was.

- **It gives** a record for each surface of each pixel, not each pixel. A pixel's first is read from places; its others from the places about it that lie on them, else they go on the list. Matte light 8 bytes; the wide lobe 8 more, only in a frame with something wide and glossy enough.
- **What is kept** for a place that isn't fresh: light × share, and its mean way, by which the reader turns it to its own normal. A place is fresh if it moved, if the glow changed, or if something moves between them (what the lamps' lists already know, with the body's box as the lamp).
- **Blur:** the first view asks at the shutter's middle (proved for half a frame); the second takes from the first by place.
- **Mist, later:** cut and cells know nothing of pixels. A cut for blocks of air and the same sum there is all it needs, and the fill's split holds there too.

**Nothing that glows: no pass, no memory, no field in any key.** All of it hangs on one count in the frame's description.

## Times to hold (L4, 1080p)

| | ms |
|---|---|
| all changing: pieces to sums | .3 to .8 *(guess; the study didn't time it)* |
| maps to read and own | 3.5 to 6.6 *(measured in the study)* |
| wide lobes, where there are any | under 1 *(guess)* |
| glow, scene and camera at rest | under .5 *(guess: read alone)* |
| 4K, all changing | 14 to 25 *(guess)*; places at 1 in 4 × 4 would keep most of it near 1080p's: to be tried on pictures |

**A Mac:** the same kernels on Metal, every pass in parts by rows or list (`rays/parts.h`), since a dispatch may hold the screen for some ms only. Finished files use them; the quick look takes the fill's columns, at no cost. Its times aren't known; the mini will tell.

## Order of work

1. The description: `throws` of a draw, bodies and their frames, g from the build; the cells on the CPU as the oracle; tests.
2. Pieces, sort, tree, sums, maps on the GPU, held to the oracle.
3. The light, matte, into `engine.lit3d`; then the fill's columns apart (its holder makes the two parts on the 53rd's first head). Pictures against exact light: the study's eight scenes, unchanged.
4. Tiles, fresh places, kept light. 5. Wide lobes. 6. Blur, 4K, see-through fronts. 7. Mac.

**Not there yet, though the picture could show it:** a glow behind clear glass (its rays ask what is opaque alone), the glow's light on surfaces painted by an author's own shader, and the blur's mean over a glow that itself moves.

**Not sure yet:** map directions in the world's frame under a body that turns (the study's only went straight); g that differs by body inside one tree, whether a line shows where two meet.
