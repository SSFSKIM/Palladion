# Drawings in the light: a drawing as the paint of a surface

Proposed by C12-cards, 2026-12-26; read once by an independent reviewer, whose four objections made rules 2, 3, 4 and 8 what they are, and by Palladion-advisor, who wants it in the 53rd and added the normal, the one store and the third sample. Rules 3 and 8 are as [the trial of 26 December](../ledgers/2026-12-26-c12-sheet-light-on-cells.md) left them. Not built. It continues rules 6 and 10 of [cards as pictures](2026-12-23-c12-card-pictures-design.md); what a picture must come to is in [the light page, "Cards"](2026-12-24-3d-light-definition.md).

## What it is for

A drawing in a 3D scene today is either ink, which shows its own colours and knows no light, or a scene-referred card, which each lamp lights in full: it is drawn path by path, with plain fills alone, no shadow falls on it and it throws none. So a drawn figure can stand in a lit set and never belongs to it.

What a film should be able to show: a theatre of paper layers under a moving lamp; a drawn character who walks out of the light into the shade of a real column and whose shadow falls on the real floor; a poster, a map, a label, a page in a room; a neon sign that is a drawing and blooms; a stained-glass drawing that throws its colours; a screen that plays a drawn animation and lights the face before it.

## The primitive

**A drawing is a paint that any surface can wear.** A drawing is everything the 2D function paints: fills, strokes, gradients, images, forms, blends, clips, groups, at rest or in motion. It gives a surface up to four things at each place: its *colour* (what it reflects), its *cover* (where it is there at all), *light that it sends*, and the *normal* by which light falls on it. A card in the light is the plainest wearer, a flat sheet whose outline is the drawing's own cover. A mesh with places of its own (`u`, `v`) is the general one: a label round a bottle, a map on a globe, a sheet that bends.

It opens more than cards: the lamp that carries a picture which C5 asks for (a window with its bars, a softbox, a screen) is a sheet's sent light; and a mask before a lamp is a sheet's cover.

**A drawn figure can be round to the light.** The engine knows each shape's outline, so it can swell a shape from it: the farther from the outline, the more it faces the eye, with a fold where a stroke lies or where the author draws one, and a height for each shape or group. A character drawn in flat colours then has a lit side, a shaded side and a bright rim that follow the lamps of the scene, while its lines stay lines. An author can also draw the normals or the height, as painters of 2D films do.

*Where its structure caps a film:* a sheet has no thickness. Its normals shade it, but one part of a figure throws no shadow on another, and its outline stays the drawn one from every side. A drawing on a mesh is as sharp as its kept cells, and a close-up asks for finer ones.

## The rules proposed

**1. One picture, two ways to read it** (binding). The words of `engine.layer2d` stay the only format.
- *By the eye, on a flat sheet:* the picture of rule 12, drawn for the frame through the plane's map. Exact cover, one fetch.
- *By a ray, and on any curved surface:* kept cells of the drawing's own coordinates, with averages of 2, 4, 8 ... cells, whatever the camera does. The sizes needed follow from the surface's size and, on a mesh, from the finest footprint in the shot, laddered as kept layers are. An animated drawing makes new cells at each frame that it changes.
- *One store* (binding): these cells are `engine.layer2d`'s products, which the frame loop's product store holds. A product is named by the drawing's content, the size of its cells and its part of the grid, by the one function that names a flat kept layer (`coverage2d::LayerView`). A layer of a drawn world (`C4`), a card and a sheet that ask for the same cells get the same product. The average levels, the normal and which samples an edge holds are further components of that product and are made only where someone reads them.

**2. A drawing is an input of the surface's material, and paths never multiply the work of light** (binding). It hands the ordinary surface material sampled values: the colour, the cover, the light sent and the normal, which is the sheet's own ("flat") until step 5; a roughness can follow. The usual scattering makes light of them, so a black line on paper keeps the paper's white glint, metal tints what it mirrors, and a coat lies over the drawing. The drawings of one sheet mix among themselves first, in encoded values as they do flat; what comes out is lit once, whatever is drawn. *A label's cover need not be its bottle's:* the author says whether what the drawing leaves empty is a hole or the material below. No second model of a material comes with this. The cover has to be known before a material's own kernel runs, and to rays, so it is read from the cells and is never a formula in such a kernel.

**3. The light on a sheet is a picture of its own, in the sheet's coordinates** (binding: where it is kept and that every sheet that shows has it; the passes provisional). This is what the [3D picture](2026-12-24-c12-3d-picture-design.md), section 5, says a layer needs. Light without shadow is smooth over a plane, and only a shadow's edge is fine. So a sheet asks lamps, sky and the rest on cells of 8 x 8 or 4 x 4 pixels, front and back apart, and only where the drawing has cover in view. A pixel reads them at the sheet's place, as it reads the drawing. Where a cell can't answer for its pixels, each of them asks for itself, at its own footprint. What decides is the test and never the author.
- *A place asks over its whole cell.* Its rays are spread over the cell, so nothing can lie between places. It takes 32 of its own at 8 x 8, or 16 at 4 x 4: that finds the shadow of a thread, which 2 with neighbours' help lose. Both sizes were right to 5 codes of 255 in 17 scenes; the quicker one is taken, with grain judged through the kernel's filter.
- *A cell can't answer* where neighbours disagree (study 10's *bends*; with real rays, shares that differ by a quarter), or where some of its rays met something, others passed, and the shadow's edge of what they met is narrower than the cell. The second is what study 10 can't see: four places that agree on the same grey of a net. Without it and the spread rays, gaps between fingers, threads, tips and fine nets are wrong by 100 to 200 codes.
- *No sizes between, and no finer cells as the end.* From the first cells it goes straight to the pixel. Cells of a pixel's size, read between four, soften every sharp edge.
- *What is kept is each lamp's share* of arriving light. The light without shadow is worked out at the pixel, so a near lamp costs no split.
- *The question is everyone's.* The cells are a list of places (position, normal, footprint, the thing's name, the moment), and what comes back is the light that arrives there, matte and mirrored apart: `3d-light`'s path for places that are no pixels of a view. When neighbours may answer for a place is render-delivery's rule (study 10). No second form of either.
- *A place keeps its source.* A cell has a fixed place on the sheet, so nothing of it changes with the camera but how fine the cells are, and that step isn't seen. A pixel that asked for itself is of its frame alone: 1 to 6% of the first cells in ordinary scenes.
- *A drawing with normals* asks what arrives by direction and not for one side of the sheet: each lamp's share and its direction are smooth over the sheet whatever the normal is, and the light from all round is kept in a few numbers by direction (`arrived.v1`, below). The material then puts the pixel's own normal to it. So relief costs no more questions. (On a mesh the triangles are surfaces like others, with the drawing as their paint, and ask as those do.)
- *Any number of sheets over one another works,* with no record for each pixel's fifth layer: today's surfaces give a pixel four at most, one a sample. Twelve full-size see-through sheets cost twelve pictures of light at a sixteenth of the pixels each, less than one layer asked at every pixel.
- *What an edge shows is right on both sides of it:* the sheet behind a figure has its own light there. Keeping only the nearest, as see-through meshes do today, would leave a bright rim round a figure whose neighbour lies in shadow.
- *Kept* while the package says that the sheet, the lamps and what casts on it rest, whatever the drawing or the camera does.
- *Gloss* depends on the eye, so of a coat or a metal this picture keeps what arrives (each lamp's share), and the lamp's own highlight is worked out at the pixel. What such a sheet mirrors is asked as any surface's.

**4. Cover is told apart from opacity** (binding). A pixel that two drawn shapes on two sheets share half and half shows no background, and a bright sign over half of it shows half of the bright sign's picture, not the picture of half its light. An averaged alpha says neither. So at a drawn edge a sheet gives which of the pixel's sample places it holds (four today, by the preset) beside its opacity there, and takes its place among solids, other sheets, films and densities sample by sample, as section 2 of the 3D picture asks of every layer. The front passes know this: they work out 64 places of an edge before they average. Where nothing else is at an edge the average is enough, and stays. A border between tiles is no edge of anything.

**5. Opaque tiles hide.** Their quads go into the raster of surfaces before anything is lit, so what lies behind a sheet costs no light, which also closes the open point of rule 14. They are a sheet's pixels like any other of its pixels and take their light from the same picture, so no line shows where a tile ends.

**6. It throws a shadow where its author says so** (`casts_shadows`, as rule 10 has it): a ray stops at the sheet's quad or the mesh's triangle, asks the tile's word, and only where that is neither empty nor opaque the alpha. *Coloured light:* a sheet that is said to be glass takes from the ray, by channel, what its colour takes. The same question serves a mask before a lamp.

**7. Light that it sends** is stated by a factor in the units of the scene, times the drawing's colour. It is seen by the camera and by the lens's glow as light, and whether it lights others is a second word, since that costs rays: then the sheet is a lamp with a picture, chosen from by its cells' averages.

**8. In a shutter** what is seen, what is drawn there and what light arrives belong to one place and one moment (binding). A narrow figure that crosses a column's shadow between the two views is lit in both and dark between them. So a pixel's moment reads the drawing and the light of that moment.
- *Cells* have moments where a sheet moves against its lamps or its casters: as many (1, 2, 4 or 8) as keep the shadow's way between two of them under a quarter of its edge's width. Eight serve a way of twice that width; past it the pixel asks for itself.
- *A pixel that asks for itself* spreads its rays over the shutter, each with the drawing of its own instant. That is exact and costs no place more. Moments alone would leave a sharp shadow that goes 32 pixels wrong by 32 to 75 codes.
- *Where the drawing rests in the picture* and only the light moves, one mean over the shutter is the exact answer.
- Where light moves with the sheet or both rest there is one moment.

**9. Ink stays ink.** A display-referred card is untouched by all of this, and stays the default.

## What it needs from others

- *C5, `3d-light`:* the ray's reader of alpha (rule 6); the lamp with a picture (rule 7) on this form; lamps, sky and mirrored light asked at given places, a sheet's cells, and not at a picture's pixels alone.
- *C2, C5:* the author's words: that a card is lit, a material on it, how much light comes through or is sent; a drawing as a mesh's paint.
- *C9:* a sheet's one picture lit once is drawn by the exact renderer already; the drawing on a mesh, the light through and the sent light are not.

## The question to the lamps, as agreed

With `3d-light` and its agent for scattered places, 2026-12-26; their kernel, being tried.

- *A table of places:* place, normal, the footprint's two sides, the thing's number, the moment (or the whole shutter), which sides are asked.
- *A list of entries:* a place's number and a part. A lamp part names a node of up to three lamps with a mask, whose shares come back in one word; the light from all round is a part of its own. Mirrored light is another question.
- *Cells come in whole groups of 8 x 8,* row by row, those not wanted marked, and each group names those to its left and right, above and below. The plan was 2 rays a place and 16 to 32 taken from its neighbours along both sides of its footprint. The trial asks for more of its own (rule 3) or, at the least, for the hits of the cell and the ring about it in the test.
- *Back,* never summed: each lamp's share; the width of the narrowest shadow's edge that the place's rays met (asked for since the trial); for the light from all round, the few numbers by direction that the view keeps. A lamp's middle direction, for drawings with normals, costs two more numbers through the filter and is timed as an addition.
- *First time:* 483,000 pairs of place and lamp, in the hardest parts of a view, 2.5 ms on an L4. What this page expects at 1080p: 40,000 to 130,000 places of 4 x 4 in a usual shot, a third to a half of that at 8 x 8, 390,000 for twelve cutouts, more only for full-size see-through sheets over one another; one lamp to four; eight moments for about 5% of the cells.

## The light from all round: `arrived.v1`

*Decided 27 December.* What comes to a sheet from the sky, a fill and other surfaces has the one form that the 3D picture's section 5 names (`arrived.v1`, `shaders/view3d/arrived.slang` on `c12/light-arrived`), and no form of the sheets' own. It fits what rule 3 asks: `matte` is all that plain paper needs, and its sixteen ways by direction are the "few numbers by direction" that a drawing with normals turns to its own normal. So a sheet's corners are asked by the finder that the view's own places have, over the list `light_places.v1` in place of the view's cells; `engine.sheet_light.paper` then adds what black and white paper make of it, and nothing that reads a card changes. Until then the light from all round lies on a sheet without shade. Two finders take a place and know nothing of a view: the short gather (`nearBy` in `shaders/view3d/gather.slang`, `c5/gather`), the frame's own and the first to build on, and whole paths (`arrivedAt` in `traced_place.slang`, `c12/arrived-by-paths`), for the keys of a film with all the light. A film uses one throughout, so which one is a word of the node's parameters. Corners that stand beside each other take neighbouring stretches of the gather's one row of numbers.

## How it is judged

Reference samples, each against the exact renderer and looked at enlarged and in motion: a paper theatre of 12 layers with a lamp that passes between them; one drawn figure walking through the shadow of a column, sharp and blurred; a drawing on a cylinder seen from near and at a glancing angle; a sign in a dark room; and a drawn figure beside a modelled one in the same light from the side, shown to eyes that aren't told what is asked: does the drawn one belong?

The measure for speed, at 1080p on an L4: twelve sheets that rest, each with a hundred paths, cost no more than twelve reads a pixel once their light is kept; under a lamp that moves, twelve cutouts (one or two seen at a pixel) and twelve see-through sheets over one another (twelve seen) are two figures, each beside one opaque mesh that fills the picture. What cells leave out beside the light at each pixel stays within 5 codes with the kernel's own rays too, and grain changes no more from frame to frame than today's at a pixel.

## Step 2, how it is built

*Provisional but for what it says of formats that others read.* A sharp frame of `engine.lit3d` with nothing in its air; plain paper, matte; every paint that a card's picture takes.

- *Which cards.* A scene-referred card is read as a picture as a display-referred one is (`card_pictures`, `CardPictures::sheets`), and drawn path by path only where that can't be. Its picture is the drawing's colour, display-linear as ever, and is turned to the light's primaries where it is read.
- *Where the light is asked: at the corners of the frame's tiles of 8 x 8 pixels*, for each sheet by itself, and not on a grid of the sheet's own. This departs from rule 3's "a place keeps its source". Such a grid needs a level for each place of a sheet seen at a slant, a table by hash to find a cell, and room that no one can count beforehand; the tile's corners need none of them: a corner's number follows from its tile. What is given up: under a camera that moves the places go over the sheet. Since each is asked over all that its tile sees, by the same points at every place, no grain can swim, and what is left is what lies between a mean over 8 pixels and the truth, which the test below holds to a few codes. To be looked at in motion before this is offered. The other thing given up is keeping a resting sheet's light while the camera moves; if its rays are found to cost what is worth keeping, a grid of the sheet can take the corners' place behind the same function (`sheetSpot`).
- *Two small nodes and one that was there.* `engine.sheet_light.cells` marks the corners of the tiles in which a sheet shows; `engine.placed_light` asks them; `engine.sheet_light.pixels` lists the pixels of tiles that the corners can't answer for; `engine.placed_light` asks those (`shadows::add_sheet_light`). No kernel of rays is written for sheets.
- *A place may stand for a piece of a plane* (binding, `light_places.v1`): `LightPlace`'s two spare words are its two sides; 0 is a point, as for a brush mark. Its rays start all over it. The spare half word of an answer has five bits a lamp: how wide the narrowest edge is that the rays met where some passed and some didn't, beside the longer side. How many rays a place has is in the list's head: 32 a corner and 16 a pixel, 128 of either where those disagree.
- *A tile's pixels ask for themselves* where its corners differ by a quarter in a lamp's share, or one met an edge narrower than twice the tile's longer side on the sheet. A table by tile has 64 bits and the first one's number.
- *The view reads it* wherever it reads a sheet's picture (what lies over a pixel without a list, and what joins one), by a kernel of its own (`view_lit_sheets`): the lamps as at any surface's place, each times its share between the four corners or the pixel's own; the light from all round as cards have it today, unshaded, until the sky and the fill are asked at places too, which comes next and is the same list with another kernel.
- *Each card is a sheet.* Cards in one plane mix after they are lit, as cards do; a drawing's own shapes mix before.
- *A sheet is seen from both sides* and lit from the one that is seen. Light through it is step 7.
- *Rays start on the sheet itself.* No ray meets a sheet, so there is nothing to step over; a start half a pixel above it moved every shadow by a third of a pixel.
- *No strip of a tile stays unseen for good.* A corner's 32 starts lie on a lattice that is even along both sides; along other ways every lattice has strips that no ray starts from, up to a pixel and a half wide, so each corner mirrors, turns and moves its own, and a tile asks where any of its four met something narrow.
- *Tests* (`cpp/render/shadows/tests/sheets_gpu_test.cpp`): against the exact shadow of bars under a lamp of any width, worked out by hand, under a camera that moves too; threads down to a third of a pixel, leaning every way; beside a mesh in its place; without shadows the same as drawn path by path.

## Step 3, how it is built

*Provisional. Written 27 December; what its test and the pictures say is added where it is known.* Without it a shadow on a card goes out in the first frame in which something moves, so step 2 is offered only together with this.

- *Always the same eight moments.* A sheet's light is asked at `(k + .5) / 8` of the shutter, where the shadows' things stand too, with the card, the lamps' places and the casters where they are then. There is no short way for a sheet that rests in light that rests: a frame has a shutter because something in it moves, and what moves may be the caster.
- *The card's place is worked out on the CPU* (`CardPictures::swept`, `thens`): for each moment one map from the picture to the card's plane, the eye, and the map to the cells of the card's picture. A shader needs no camera of its own for it. A frame that would ask more places than a list of places holds draws its lit cards by their paths.
- *Two small nodes ask* (`engine.sheet_light.swept.cells`, `.swept.pixels`), as in a sharp frame: the corners of the tiles in which a sheet shows at or beside a moment, then the pixels of the tiles whose corners can't answer. A corner has 8 rays a moment and a pixel's place 64 at most, and each moment's rays are turned against the others', so the shutter's mean is of as many as a sharp frame has.
- *The light is made into what white and black paper send* (`engine.sheet_light.paper`), once a place and moment, in six half floats: black's, and white's less black's. Matte paper of any colour lies on the line between them, so what reads a card in a shutter needs one multiply and add for it and knows nothing of lamps. This departs from the first plan, which lit each card where the shutter reads it. Only that kernel changes when the sky and the fill are asked at places. Relief (step 5) needs a line for each of a few directions instead.
- *Where it is read.* `CardReader::whole` gives the card's unlit colour and `shows` lights it, between a tile's four corners and two moments or from the pixel's own two; what orders, cuts and hides cards doesn't know of light. The kernels that do are modules of their own (`LIT_CARDS`), for frames that have a sheet; the glow reads the same records.
- *What a pixel makes of it.* A card in the light shows scene light, and how much of the pixel it is sent from (`CardShown`): the two numbers that solids have in a pixel's sum over the shutter. So its light is averaged with theirs and goes through the exposure and the look once, with the rest, and ink cards lie before and behind it as they do with solids. The first build took it through the look at each moment and mixed it as shown light: paper of half the opacity before something ten times as bright as white then went dark in the first frame in which anything moved.
- *Eight moments show as eight* where a narrow thing goes by fast: its shadow on a card is as many stripes, as on any surface, since everything that casts stands at the shutter's eight moments.
- *What is left out.* A lamp's strength and colour are those of the middle of the shutter, as for surfaces in such a frame. A sheet hidden by a nearer thing is asked too. Frames with lines or with something in the air draw lit cards by their paths, sharp and blurred alike.
- *Tests* (`SheetsThatMove`): a blurred frame against the mean of 48 sharp ones: a column's shadow over a resting sheet, a sheet that goes through it, comes nearer or turns, a camera that moves, a narrow figure, and a see-through sheet.

## Order

1. *Done, 26 December:* [the trial of rule 3](../ledgers/2026-12-26-c12-sheet-light-on-cells.md), with light known exactly at each place. Left for step 2: grain through the kernel's filter in wide soft edges and under the sky while a lamp moves, real casters, the look `film`, a sheet turned in its plane and seen at a slant.
2. Rules 2 to 5 for flat sheets, sharp, plain paper; the refusals of paints on lit cards go.
3. The shutter (rule 8).
4. Shadows and coloured light thrown (rule 6), with `3d-light`: the kept cells with averages. Before relief, because a room that is painted by hand has nine places where a drawn thing's shadow lies on another, and a thing without one floats at once, while a gradient stands in for a normal well enough (C4's count over its first real scene).
5. Drawings that are round to the light: a trial of the swelling on drawn figures first, then the normal as a component of the picture.
6. The drawing on a mesh, and the material's words.
7. Light sent, and light through paper.
