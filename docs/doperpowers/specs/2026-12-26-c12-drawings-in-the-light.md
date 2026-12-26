# Drawings in the light: a drawing as the paint of a surface

Proposed by C12-cards, 2026-12-26. Not built. It continues rules 6 and 10 of [cards as pictures](2026-12-23-c12-card-pictures-design.md); what a picture must come to is in [the light page, "Cards"](2026-12-24-3d-light-definition.md).

## What it is for

A drawing in a 3D scene today is either ink, which shows its own colours and knows no light, or a scene-referred card, which each lamp lights in full: it is drawn path by path, with plain fills alone, no shadow falls on it and it throws none. So a drawn figure can stand in a lit set and never belongs to it.

What a film should be able to show: a theatre of paper layers under a moving lamp; a drawn character who walks out of the light into the shade of a real column and whose shadow falls on the real floor; a poster, a map, a label, a page in a room; a neon sign that is a drawing and blooms; a stained-glass drawing that throws its colours; a screen that plays a drawn animation and lights the face before it.

## The primitive

**A drawing is a paint that any surface can wear.** A drawing is everything the 2D function paints: fills, strokes, gradients, images, forms, blends, clips, groups, at rest or in motion. It gives a surface up to three things at each place: its *colour* (what it reflects), its *cover* (where it is there at all), and *light that it sends*. A card in the light is the plainest wearer, a flat sheet whose outline is the drawing's own cover. A mesh with places of its own (`u`, `v`) is the general one: a label round a bottle, a map on a globe, a sheet that bends.

It opens more than cards: the lamp that carries a picture which C5 asks for (a window with its bars, a softbox, a screen) is a sheet's sent light; a mask before a lamp is a sheet's cover; and a drawing as height or roughness on a surface needs no other machinery later.

*Where its structure caps a film:* a sheet has no thickness and one normal a place, so it isn't modelled by light like a round body; that needs a drawing of normals or height, a fourth thing to give. A drawing on a mesh is as sharp as its kept cells, and a close-up asks for finer ones.

## The rules proposed

**1. One picture, two ways to read it** (binding). The words of `engine.layer2d` stay the only format.
- *By the eye, on a flat sheet:* the picture of rule 12, drawn for the frame through the plane's map. Exact cover, one fetch.
- *By a ray, and on any curved surface:* kept cells of the drawing's own coordinates, with averages of 2, 4, 8 ... cells, whatever the camera does. The sizes needed follow from the surface's size and, on a mesh, from the finest footprint in the shot, laddered as kept layers are. An animated drawing makes new cells at each frame that it changes.

**2. The light at a place does not depend on the drawing** (binding: this is what makes it cheap). What arrives at the sheet is found once for each sheet that a pixel sees, at the sheet's plane there, and multiplies the colour that the picture has: a hundred paths on a sheet cost one question to the lamps. The drawings of one sheet mix in encoded values first, as they do flat; the result is decoded, lit once, and laid on what is behind as light.

**3. Which sheets a pixel asks for** (binding that none that shows is left out; the passes provisional).
- *Where a tile of the picture is opaque,* it is a surface: its quads go into `engine.surfaces.drawn` with a number like a triangle's, and shadows, light from all round, mirrored rays and motion follow with nothing new. What it hides is not lit, which also closes the open point of rule 14.
- *Where a tile is partly covered,* a compute pass goes through the pixel's sheets from the nearest on, as `flat_walk.slang` does, and keeps a record of each that has cover there until one hides the rest: pixels at a drawn edge have two or three, others one. The records are in the surfaces' own form, so the nodes that ask lamps, the sky and the rest read them unchanged. A pixel at the edge of one sheet so has the right light on the sheet behind it too. Keeping only the nearest, as see-through surfaces do today, would leave a bright rim round every figure whose neighbour lies in shadow.

**4. Its material.** Paper unless said otherwise: rough, two-sided, lit from the side that is seen. The words that a surface has (roughness, metal, coat) hold for a sheet as for a mesh. *Light through paper* is one number, the share of what arrives from behind that comes through, scattered: a lantern, a shadow play, a leaf.

**5. It throws a shadow where its author says so** (`casts_shadows`, as rule 10 has it): a ray stops at the sheet's quad or the mesh's triangle, asks the tile's word, and only where that is neither empty nor opaque the alpha. *Coloured light:* a sheet that is said to be glass takes from the ray, by channel, what its colour takes. The same question serves a mask before a lamp.

**6. Light that it sends** is stated by a factor in the units of the scene, times the drawing's colour. It is seen by the camera and by the lens's glow as light, and whether it lights others is a second word, since that costs rays: then the sheet is a lamp with a picture, chosen from by its cells' averages.

**7. In a shutter** the sheet's light is found in the two views, kept without the colour, and read at the sheet's own place at each moment; the picture is read at that moment as now. A figure that runs from light into shade so has the shade's edge on the wall's side and its own lines sharp along their way.

**8. Ink stays ink.** A display-referred card is untouched by all of this, and stays the default.

## What it needs from others

- *C5, `3d-light`:* the ray's reader of alpha (rule 5); the lamp with a picture (rule 6) on this form.
- *C2, C5:* the author's words: that a card is lit, a material on it, how much light comes through or is sent; a drawing as a mesh's paint.
- *C9:* a sheet's one picture lit once is drawn by the exact renderer already; the drawing on a mesh, the light through and the sent light are not.

## How it is judged

Reference samples, each against the exact renderer and looked at enlarged and in motion: a paper theatre of 12 layers with a lamp that passes between them; one drawn figure walking through the shadow of a column, sharp and blurred; a drawing on a cylinder seen from near and at a glancing angle; a sign in a dark room.

The measure for speed: a sheet that fills the picture costs what one opaque mesh there costs plus one read, whatever is drawn on it, and the paper theatre at 1080p no more than 1.5 times a scene of the same pixels with one layer.

## Order

1. Rules 2 and 3 for flat sheets, sharp: opaque tiles as surfaces, records for the rest, plain paper; the refusals of paints on lit cards go.
2. The shutter (rule 7).
3. Shadows and coloured light thrown (rule 5), with `3d-light`: the kept cells with averages.
4. The drawing on a mesh, and the material's words.
5. Light sent, and light through.
