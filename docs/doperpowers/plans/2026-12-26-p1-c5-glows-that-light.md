# C5: what glows lights the scene, in the engine

For the 55th, on `c5/glow`. The form, its proof and its numbers: `spikes/glow/GLOW.md` on `c5/glow-study`. This page is only how it stands in the engine; what isn't marked binding may change with evidence.

**What an author gets.** Whatever gives off light (`emission` × `lights_others`: a solid, a surface, a tube, copies of any) lights the scene as exact light does, with its shadows, still, moving, bending or changing. No word is needed.

## Who carries which light

**[binding] The split is by arrival, not by body, as it is for lamps** (agreed with the holder of the measured fill). This part has the first arrival of every glow at a surface. The fill has what surfaces send on of it. So nothing is counted twice, no body ever changes hands, and none can jump when it begins to move. A still sign gets its shadows too, which the fill's 64 places can't show; in a still scene its light is kept, so it costs little.

- The fill keeps the first arrival as columns of their own beside the sent-on ones. A reader takes the sent-on ones and either this part or those columns, never both. The latter are for `--light quick`, for what a mirrored ray meets, for a device without rays, and for cards until they are asked at places as painted marks are.
- A frame reads the measured light from one grid (`engine.sent_grid`). Where some of it comes straight of glows, that grid is twice as high: the sum, and under it the same without what comes straight. A surface that has this part's light reads the lower one. Painted surfaces, what a mirrored ray meets and what is seen in clear solids read the whole sum.
- **[binding] Both sides name the same draws.** What this part leaves out, the measured one must keep, and the other way round: a body whose shader reads a picture that the frame itself makes or a camera's view, and the cut faces of a body in which a shader has a say, are the measured light's on both sides (`shader_shines` in `cpp/eval/src/scene.cpp`, `listed` in `sent_light.cpp`, `Faced::with` in `cpp/render/cuts`).
- Emission counts with its image, its corners' or its copy's own value, and with opacity. Unlit things and what a lamp `stands_in` give nothing. A double-sided surface gives on both sides, any other on its front. What casts no shadow shines and blocks nothing, itself included. What a surface's shader or a `Matter` gives off is asked of the shader itself, piece by piece, by a kernel that the build compiles beside its others where the code can give light (`shaderc::shining_kernel`). A piece gets its light in one function, `lightOf` in `shaders/glow/pieces.slang`, and nowhere else.
- **Where mirrors meet it.** A polished surface mirrors the body itself, by rays, and `mirror.slang` says with what weight. This part adds 1 − that weight of the lobe, so nothing is missing or double between them: a gloss sees the tile's glows as ellipses (`glintsIn` in `shaders/view3d/lamps_of.slang`), each with the light it sends to the tile's four corners. The part let by is the matte one's.
- **Which draws are this part's** the frame says: `Scene3::glow.draws`. The gather leaves those draws' own light out on the first way from a pixel, and keeps what they light further on.
- **In which scenes:** in every one in light. Whether any lamp casts a shadow has no say.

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
- **g**, the side of a cell with a map, is one number for each body and the whole film: the finest power of two with at most 16 k maps over all bodies, from the most area each has. The build finds it from the shapes that the fill gathers, in a field of its own. A formula's area is known only at the build's moments: the largest of them times a margin is taken. Where a frame has more all the same, cells at the bound aren't split further, and nothing is refused; with more bodies than cells the last cell has what is left. The study's lengths go with it: leaves g/2, the map's blockers g/2, "close by" 4 g.
- **Sizes:** piece 48 bytes, cell 96 + 40, map 1 KB, kept places 2 KB (three numbers of 10 bits each in the cell's box; the study has 6 KB). At the bound about 110 MB; the study's scenes 1 to 80. Places are counted from an anchor, the scene's origin rounded to 1024 m, so that a camera's move doesn't make the maps anew.
- **The sort, the tree and the sums are a part of their own**, `shaders/cells` and `cpp/render/cells`, that knows nothing of light. Its user writes a 64-bit key for each item and says in one Slang module what an item gives, what a cell holds and how two are joined. The part leaves the items' order, the leaves, cells and pairs, and the sums by number, in one order on every device. How it is used stands at the head of `cells.h`. Strands of hair and fur are its second user: a count, a mean direction and a colour instead of light.

**`engine.glow_rays`**: one structure over the shapes that the lamps' have anyway. The 8 bits of a ray's mask tell bodies: one for all that doesn't glow, seven for glowing bodies. A ray leaves out its target's own body, whose hiding is in the maps, so one glow throws another's shadow sharply. More than seven bodies share bits (a crowd). *What is seen where two of them share one:* the shadow that the one throws in the other's light has no sharp edge: it comes from the maps, 8 directions a side, so it is some 20° wide seen from the glow and strong only close behind the one that throws it. The light's sum is right. In a swarm nobody finds it, as each gives a small part; between two large glows of a scene with more than seven bodies it can show. So the seven largest by light get bits of their own, for the whole film, and the rest share.

**`engine.glow_light`**: tiles → fields → places → widths → rows, columns → read → own rays on the list → `Light` and a record for each further surface of a pixel. What each pass does stands at the head of `shaders/glow/light.slang`. Why it is so:

- **A tile's cut in two.** One list for 16 × 16 pixels is fine enough only if what lies in them is one thing. So a tile has two lists, parted where one thing stands before another, else by the two ways that its surfaces face (a ball on its floor), else by depth. A cut that doesn't fit its room is made again coarser, and the last time cells are opened only while there is room: so it always holds all of the light. A place then opens the cells that are too coarse for it.
- **Fields.** Most of a tile's cells are so far off that their light goes evenly across it. They are summed once, at the eight corners of a box about the tile's surfaces, for each way that a normal can turn; a pixel reads the box by its place and normal. Near cells are summed for each place.
- **Light and shadow apart.** With nothing in the way the light is worked out, not asked by chance, so it has no grain. Rays tell only how much of it is let by, and only that is filtered. The widths of the filter are those the rays find, for each colour by itself (one glow's shadow may be sharp where another's is not), and longer along a straight edge.
- **What asks for itself.** A pixel on a thin thing, at a sharp shadow or with no place on its surface sends rays of its own and is filtered with others like it.
- **Even lots.** The rays' chances come from a scrambled Sobol sequence along the picture's Morton order, by pixel and cell, never by frame: nothing boils.
- **A body's own shadow on others** is in its maps from 4 sides of a cell on; what is nearer is found by rays, so a letter of a sign throws a sharp shadow of its own strokes.
- **It comes to a lit view by the ports of the all-round light**, as one more element of them, told apart by its form (`glow_light.v1`). So no lit view has a kind of its own for glows, and one with neither is as it was.
- **Blur:** the first view asks at the shutter's middle (proved for half a frame); the second takes from the first by place.
- **Mist, later:** cut and cells know nothing of pixels. A cut for blocks of air and the same sum there is all it needs, and the fill's split holds there too.

**Nothing that glows: no pass, no memory, no field in any key.** All of it hangs on one count in the frame's description.

## Times (L4, 1080p, ms)

| | aim | measured on 2026-12-28 |
|---|---|---|
| all changing: pieces to sums (`engine.glow`) | .3 to .8 | .2 to .4 |
| `engine.glow_light`, camera and glow moving | 3.5 to 6.6 (the study's) | 9.9 a screen, 11.6 a neon sign, 14.8 cracks, 23.4 a swarm, 23.5 a stream of lava |
| glow at rest, the camera moving | | 8.5 to 8.9 |
| all at rest | under .5 | the kept picture: nothing |
| 4K, all changing | 14 to 25 *(guess)* | not measured; places at 1 in 4 × 4 would keep most of it near 1080p's |

The aim stands, and it is the first thing to do next. In the stream, the rays that single pixels ask for themselves (`own`) take 11.4 of the 23.5, the places 5.9, the tiles 2.4. The numbers are the least of thirty rounds on a card that others used too.

**A Mac:** the same kernels on Metal, every pass in parts by rows or list (`rays/parts.h`), since a dispatch may hold the screen for some ms only. Finished files use them; the quick look takes the fill's columns, at no cost. Nothing of it has run on a Mac.

## Order of work

1. The description: `throws` of a draw, bodies and their frames, g from the build; the cells on the CPU as the oracle; tests.
2. Pieces, sort, tree, sums, maps on the GPU, held to the oracle.
3. The light, matte, into `engine.lit3d`; then the fill's columns apart (its holder makes the two parts on the 53rd's first head). Pictures against exact light: the study's eight scenes, unchanged.
4. Tiles, fresh places, kept light. 5. Wide lobes. 6. Blur, 4K, see-through fronts. 7. Mac.

**Not there yet, though the picture could show it:**

- What lies behind or inside a clear solid, what an author's own shader paints, mirrored things and cards have the measured light of glows, which has no sharp shadows.
- Blur asks at the shutter's middle, so the shadow of a glow that itself moves fast has one place in a blurred frame.
- A tube so thin that a cell is thicker than it is (5 mm in a room) lights as a line of cells: right in sum, coarse close by.
- A sharp shadow that only a small part of a colour's light throws comes out too soft, since the filter has one width for a colour: in `church_window`, the column's shadow in the light of the farthest pane, a step of 10 codes.
- Hair, fur and mist aren't lit by cells. Both can ask the same tree: `shaders/cells` knows nothing of who asks.
- More than about 16 thousand glowing bodies share cells, by where they stand.
- Solids that carry one of the ready materials (`materials` table) have their glow by their shader's kernel, one compile for each; one kernel over the table would do for all.

**Not sure yet:** map directions in the world's frame under a body that turns (the study's only went straight); g that differs by body inside one tree, whether a line shows where two meet.
