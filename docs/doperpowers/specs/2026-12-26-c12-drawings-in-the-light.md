# Drawings in the light: a drawing as the paint of a surface

Proposed by C12-cards, 2026-12-26; read once by an independent reviewer, whose four objections made rules 2, 3, 4 and 8 what they are, and by Palladion-advisor, who wants it in the 53rd and added the normal, the one store and the third sample. Not built. It continues rules 6 and 10 of [cards as pictures](2026-12-23-c12-card-pictures-design.md); what a picture must come to is in [the light page, "Cards"](2026-12-24-3d-light-definition.md).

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

**2. A drawing is an input of the surface's material, and paths never multiply the work of light** (binding). It hands the ordinary surface material sampled values: the colour, the cover, the light sent and the normal, which is the sheet's own ("flat") until step 4; a roughness can follow. The usual scattering makes light of them, so a black line on paper keeps the paper's white glint, metal tints what it mirrors, and a coat lies over the drawing. The drawings of one sheet mix among themselves first, in encoded values as they do flat; what comes out is lit once, whatever is drawn. *A label's cover need not be its bottle's:* the author says whether what the drawing leaves empty is a hole or the material below. No second model of a material comes with this. The cover has to be known before a material's own kernel runs, and to rays, so it is read from the cells and is never a formula in such a kernel.

**3. The light on a sheet is a picture of its own, in the sheet's coordinates** (binding: where it is kept and that every sheet that shows has it; the passes provisional). This is what the [3D picture](2026-12-24-c12-3d-picture-design.md), section 5, says a layer needs. Light without shadow is smooth over a plane, and only a shadow's edge is fine. So a sheet asks lamps, sky and the rest on cells of about 4 x 4 pixels, front and back apart, finer where neighbours differ (a shadow's edge, a near lamp), down to each pixel where the test asks for it, and only where the drawing has cover in view. A pixel reads it at the sheet's place, as it reads the drawing. What decides is the test and never the author.
- *The question is everyone's.* The cells are a list of places (position, normal, footprint, the thing's name, the moment), and what comes back is the light that arrives there, matte and mirrored apart: `3d-light`'s path for places that are no pixels of a view. When neighbours may answer for a place is render-delivery's rule (study 10). No second form of either.
- *A place keeps its source.* A cell has a fixed place on the sheet, so nothing changes with the camera but how fine the cells are.
- *A drawing with normals* asks what arrives by direction and not for one side of the sheet: each lamp's share and its direction are smooth over the sheet whatever the normal is, and the light from all round is kept in a few numbers by direction. The material then puts the pixel's own normal to it. So relief costs no more questions. (On a mesh the triangles are surfaces like others, with the drawing as their paint, and ask as those do.)
- *Any number of sheets over one another works,* with no record for each pixel's fifth layer: today's surfaces give a pixel four at most, one a sample. Twelve full-size see-through sheets cost twelve pictures of light at a sixteenth of the pixels each, less than one layer asked at every pixel.
- *What an edge shows is right on both sides of it:* the sheet behind a figure has its own light there. Keeping only the nearest, as see-through meshes do today, would leave a bright rim round a figure whose neighbour lies in shadow.
- *Kept* while the package says that the sheet, the lamps and what casts on it rest, whatever the drawing or the camera does.
- *Gloss* depends on the eye, so of a coat or a metal this picture keeps what arrives (each lamp's share), and the lamp's own highlight is worked out at the pixel. What such a sheet mirrors is asked as any surface's.

**4. Cover is told apart from opacity** (binding). A pixel that two drawn shapes on two sheets share half and half shows no background, and a bright sign over half of it shows half of the bright sign's picture, not the picture of half its light. An averaged alpha says neither. So at a drawn edge a sheet gives which of the pixel's sample places it holds (four today, by the preset) beside its opacity there, and takes its place among solids, other sheets, films and densities sample by sample, as section 2 of the 3D picture asks of every layer. The front passes know this: they work out 64 places of an edge before they average. Where nothing else is at an edge the average is enough, and stays. A border between tiles is no edge of anything.

**5. Opaque tiles hide.** Their quads go into the raster of surfaces before anything is lit, so what lies behind a sheet costs no light, which also closes the open point of rule 14. They are a sheet's pixels like any other of its pixels and take their light from the same picture, so no line shows where a tile ends.

**6. It throws a shadow where its author says so** (`casts_shadows`, as rule 10 has it): a ray stops at the sheet's quad or the mesh's triangle, asks the tile's word, and only where that is neither empty nor opaque the alpha. *Coloured light:* a sheet that is said to be glass takes from the ray, by channel, what its colour takes. The same question serves a mask before a lamp.

**7. Light that it sends** is stated by a factor in the units of the scene, times the drawing's colour. It is seen by the camera and by the lens's glow as light, and whether it lights others is a second word, since that costs rays: then the sheet is a lamp with a picture, chosen from by its cells' averages.

**8. In a shutter** what is seen, what is drawn there and what light arrives belong to one place and one moment (binding). A narrow figure that crosses a column's shadow between the two views is lit in both and dark between them. So where a sheet moves against its lamps or its casters, its picture of light has moments, as many as the shadow's way over the sheet needs (1, 2, 4 or 8), and a pixel's moment reads the drawing and the light of that moment. At a sixteenth of the pixels eight moments cost half of what one view of the scene asks. Where light moves with the sheet or both rest there is one.

**9. Ink stays ink.** A display-referred card is untouched by all of this, and stays the default.

## What it needs from others

- *C5, `3d-light`:* the ray's reader of alpha (rule 6); the lamp with a picture (rule 7) on this form; lamps, sky and mirrored light asked at given places, a sheet's cells, and not at a picture's pixels alone.
- *C2, C5:* the author's words: that a card is lit, a material on it, how much light comes through or is sent; a drawing as a mesh's paint.
- *C9:* a sheet's one picture lit once is drawn by the exact renderer already; the drawing on a mesh, the light through and the sent light are not.

## The question to the lamps, as agreed

With `3d-light` and its agent for scattered places, 2026-12-26; their kernel, being tried.

- *A table of places:* place, normal, the footprint's two sides, the thing's number, the moment (or the whole shutter), which sides are asked.
- *A list of entries:* a place's number and a part. A lamp part names a node of up to three lamps with a mask, whose shares come back in one word; the light from all round is a part of its own. Mirrored light is another question.
- *Cells come in whole groups of 8 x 8,* row by row, those not wanted marked, and each group names those to its left and right, above and below. A place asks 2 rays and takes 16 to 32 from its neighbours along both sides of its footprint, each as far as that side's length allows. Without neighbours it would need 16 of its own, which it asks only where they disagree.
- *Back,* never summed: each lamp's share; for the light from all round, the few numbers by direction that the view keeps. A lamp's middle direction, for drawings with normals, costs two more numbers through the filter and is timed as an addition.
- *First time:* 483,000 pairs of place and lamp, in the hardest parts of a view, 2.5 ms on an L4. What this page expects at 1080p: 40,000 to 130,000 places in a usual shot, 390,000 for twelve cutouts, more only for full-size see-through sheets over one another; one lamp to four; eight moments for about 5% of the cells.

## How it is judged

Reference samples, each against the exact renderer and looked at enlarged and in motion: a paper theatre of 12 layers with a lamp that passes between them; one drawn figure walking through the shadow of a column, sharp and blurred; a drawing on a cylinder seen from near and at a glancing angle; a sign in a dark room; and a drawn figure beside a modelled one in the same light from the side, shown to eyes that aren't told what is asked: does the drawn one belong?

The measure for speed, at 1080p on an L4: twelve sheets that rest, each with a hundred paths, cost no more than twelve reads a pixel once their light is kept; under a lamp that moves, twelve cutouts (one or two seen at a pixel) and twelve see-through sheets over one another (twelve seen) are two figures, each beside one opaque mesh that fills the picture. What the light on 4 x 4 cells leaves out beside the light at each pixel is measured in the picture before it is bound.

## Order

1. A trial that decides rule 3: the light of one sheet on cells, against the exact renderer and against asking at each pixel, with a shadow's edge, a near lamp, a sheet seen at a glancing angle, and a thin caster close to it (a drawn hand 2 cm before the sheet).
2. Rules 2 to 5 for flat sheets, sharp, plain paper; the refusals of paints on lit cards go.
3. The shutter (rule 8).
4. Drawings that are round to the light: a trial of the swelling on drawn figures first, then the normal as a component of the picture.
5. Shadows and coloured light thrown (rule 6), with `3d-light`: the kept cells with averages.
6. The drawing on a mesh, and the material's words.
7. Light sent, and light through paper.
