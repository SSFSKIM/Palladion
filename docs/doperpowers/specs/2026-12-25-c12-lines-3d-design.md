# Lines in space and points of light

> **Parent:** `C12`'s [3D picture](2026-12-24-c12-3d-picture-design.md), section 3. Measured beforehand in [the study of the form](../ledgers/2026-12-25-3d-picture-study-lines.md), which says how a line is drawn and why. Owner: `C12-lines-3d`. The record is settled with the schema's owner and with `C3` (2026-12-25); what an exact picture of it is, [C9's definition](2026-12-24-3d-light-definition.md) says ("Lines and points in space"). Status: built, reviewed, in the 52nd; lines by tiles in the 54th; a line's own glow and `P.Sparks` offered for the 55th; on Metal under way (`c12/lines-metal`).

## What it is for

An axis, a curve through space, field lines, trajectories, the arcs of flights over a globe, wires, rain, sparks, stars. Today each is a tube of triangles: from a distance it breaks into dots, in motion it is a comb, and ten thousand of them are out of reach. Afterwards a line is even and unbroken at any width, soft in motion, with its true brightness, and a crowd of them costs about what one does.

## The record

```
enum LineWidth : ubyte {
  Frame = 0,  // units of the frame, as every stroke's: as wide on the screen wherever the line stands
  Space = 1,  // units of the node's own space, across: a round thread of that thickness
}

/// Lines in a 3D scene, and points of light: so thin that they have a width and a colour and no other shape. A row of `table`
/// is a point; rows that follow one another in a line are joined by straight pieces, whose corners show when a camera comes
/// close: how many rows there are is their maker's to choose, up to 2^20 of all lines and their copies in a frame, and 2^24 of
/// all its shutter steps. Between two rows a width runs evenly, and a colour as its
/// column's kind mixes two samples: a Color in the encoded values, a Light in linear light; the node's own multiplies after.
/// One narrower than a pixel is a pixel wide, its light and its cover spread over that (root I4).
/// Where two cross, the nearer piece lies over the farther by where the middles of the two are, so a long straight line that
/// others pass behind and before takes several rows. Where the two touch in space, as lines of one plane
/// do, the later in the scene lies over the earlier; of one node, the later row.
///
/// DisplayReferred, it is a drawing: StrokeColor times StrokeOpacity is what is shown, no light, look or haze on it. Else it is
/// light of its own, Emission; with a BaseColor over 0 it is lit too, as a round thread. StrokeWidth, Opacity, TrimStart to
/// TrimEnd (the share of every line that is there) and MotionBlur are both kinds'. Solids hide it.
table Lines {
  table:uint (id: 0);               // the node; the columns below are its own, 0xFFFFFFFF for none
  place:uint (id: 1);               // a Place 3 wide, in this node's space
  line:uint = 4294967295 (id: 2);   // a Whole 1 wide: rows that follow one another and have the same are one line.
                                    // None: all rows are one. A row that is not there parts its line in two
  dots:bool (id: 3);                // no row is joined to another: stars, sparks. StrokeWidth is how large each is
  closed:bool (id: 4);              // the last row of each line is joined to its first, where all of its rows are there
  /// Of Frame, the width is of the frame that its camera shows, a second camera's too, and no scale changes it, a copy's
  /// neither. Of Space it is scaled as all of its space is.
  width_in:LineWidth (id: 5);
  cap:LineCap = Round (id: 6);
  covers:bool = true (id: 7);       // it hides what is behind it by its opacity. False: it adds its light; a drawn one then
                                    // adds as the blend mode Screen does
  casts_shadows:bool (id: 8);
  /// How far motion may smear it across itself, in its own widths, its light staying the same; 0: as far as it goes. At a
  /// point of a line let d be the way across itself that it goes within its share of the shutter, and w its width after "at
  /// least a pixel": its poses then move about the middle by the factor min(1, most_smear * w / |d|).
  most_smear:double (id: 9);
  // Of each row; the node's own multiplies them.
  width:uint = 4294967295 (id: 10); // a Number 1 wide, times StrokeWidth
  color:uint = 4294967295 (id: 11); // a Color or a Light 3 or 4 wide, times StrokeColor or Emission in linear light; a fourth
                                    // is an opacity
  light:uint = 4294967295 (id: 12); // a Number 1 wide, times Emission; not of a drawn one
  shown:uint = 4294967295 (id: 13); // a Number or a Whole 1 wide: at 0 the row is not there
  // Of each line, read at its first row.
  start:uint = 4294967295 (id: 14); // Numbers 1 wide, in place of TrimStart and TrimEnd
  end:uint = 4294967295 (id: 15);
  along:uint = 4294967295 (id: 16); // a Number 1 wide, 0 at a line's first row to 1 at its last, never falling: how the two are
                                    // counted. None: by the rows, evenly
  glow:LineGlow (id: 17);           // with GlowSize and GlowStrength. It fades with the line's own opacity, and a thin line has less
                                    // of it than a thick one, as in 2D
}
```

`PropertyId.MotionBlur`, 1 wide: *the share of the shutter, about its middle, that the node is seen for: 1 as filmed, 0 sharp. What it sends is still the whole shutter's: only the way is shorter. Base 1; held between 0 and 1.* It names no line, since layers at a distance take it too.

The table holds every number. A curve by formula is a table with a Formula column of the row; points are a Constant column, a simulation a Sampled one, ten thousand arcs one table and one node.

**Refused by name** (`LINES_INVALID`): a table or a column that there is not; a column of another kind or width than named above; no `place`; `closed` with `dots`; `light` on a drawn one; a `most_smear` below 0 or no number; more than 2^20 rows, those of every copy counted. A frame whose lines have more than that together is refused as it is drawn, by the numbers of all of them. **Not drawn yet** (`NOT_DRAWN_YET`, by the package's check at the build): `casts_shadows`, a `BaseColor` over 0 on a line of light, a Lines under a `Copies` whose rows give it a colour.

**Words for authors** (`C3`): `P.Curve3D(f)` is a drawn line with `stroke_width=4`; `emission=` makes it light; `thickness=` a tube, as today. `blend="plus"` or `"screen"` writes `covers = false`. `motion_blur=` is the property; a drawn line has `most_smear = 3` by itself, light has none. `along` is the length wherever it is known, or `Create` runs unevenly along a curve by formula.

**Sparks** (`P.Sparks`, `python/palladion/three_d/sparks.py`) are a table with formulas and one Lines of `dots`, and nothing in the engine knows of them: a spark's place at a moment is where it was born, how fast it left and how the air slows it, in closed form with its bounces, so any frame stands alone. What moved or changed when it was born is read there and then (`ago` in a table's formula). Known there: a bounce inside one shutter is a small bowl, since a point's way is a parabola through three places; `floor=` is one endless level; and in a frame that is drawn step by step, as one with mist in the air is, a streak blooms from its middle alone.

## How a picture takes them

**Against the exact picture** (`C9`'s renderer; lines among mist and shafts of light): the mean is .47 of an 8-bit code off, the 99th percentile 6, and .6 % of the pixels are off by more than 8.

Each piece is drawn once for a shutter step's whole part of the shutter, as one quad over the room that it sweeps (`shaders/view3d/lines_draw.slang`), into pictures of their own beside the view: one for the lines that are light and one for those that are shown. Then they are laid over each of a pixel's samples in the order of their distance, among its glass and cards too (`lines_over.slang`). Nothing of a line is developed there. A sample keeps root `I4`'s means, and a line adds to them:

- **its light, as light.** So one that passes the same place in several of the shutter's steps adds up there before the look sees it.
- **the cover at which that was sent, `C`**: the part of the pixel that the line touches in the whole shutter. A step knows that from how the line moves within it, as if it went on so; so a line at rest is even across the pixels that it lies between, and one in motion is as bright as its light is in all.
- **Opacity is a share of the picture**, as a surface's is: a line of light at half its opacity shows half of itself and half of what is behind it, whether that is lit or shown. Of one that only adds its light it is a share of the light.
- **What a line is thinner than a pixel**, light has less of at each place, as a lens spreads it before the film; what is shown has fewer places.

**Evenly in space.** Between two rows a share of the line, a colour and a light go evenly in space and not in the picture, which shows the farther half of a line shorter: so a line's tip stands where a thing at the same share stands, two rows are enough for a straight line behind and before solids, and only lines that pass before and behind each other need more. What of a piece lies behind the camera counts for nothing of its length.

**Which lies over which.** The pieces are drawn from the farthest to the nearest, by their middles. That says nothing of lines that touch: axes, their ticks and a grid on one plane, a curve drawn on it. There the later in the scene lies over the earlier, as in a flat drawing: a piece that lies on one of an earlier line, or crosses it at the same depth as far as a pixel can tell, counts as no farther than that piece, and of two that count the same the later is drawn later (`linesLying`, `linesOver`). It is looked at three times, so a curve may lie on a tick that lies on an axis that lies on a grid; for 4,096 points a step, of the nodes with the fewest rows; in a crowd of more nobody sees it.

**Places far from 0** are kept from where their table counts them (`RowAsk::counted`), so a line a million units away has the same bits after the point as one at 0.

**Where it can't be divided.** Two pieces that meet share their pixels by the plane that halves their angle. A line that goes back the way it came has no such plane: both pieces end round there, and where they lie on each other the line is there twice, as where it crosses itself.

Films (surfaces that let nearly all through, folded without a list) are off in a frame with lines, since a line may lie before one.

### Where a shutter is looked up in few views

A moving frame on Vulkan is drawn from two views and not from eight steps (`engine.shutter.lookup`). None of those views has the lines. A line's place at a moment is known, so it needs no view of its own: each piece is laid **once for the whole shutter**, and what stands before it at a moment is asked of the views. Such a frame always has its views as nodes of their own (`TodayRoots::wide`), so that what stands there is a product which others read too. `engine.shutter`, which draws its views itself, draws no frame that has lines.

- **By tiles, not by a raster.** `engine.lines.tiles` sets each piece up once and writes it into the tiles of 16 pixels that it can touch in the shutter, the nearest first; `engine.lines.drawn` goes through its tile's pieces for each pixel (`cpp`'s `lines_tiles.h`, `shaders/view3d/lines_tiles.slang`, `lines_lay.slang`). One piece may touch two tiles and the next a hundred, so 64 lanes share out what 64 pieces touch: first the rows of tiles, then those rows' tiles. A raster of the pieces' quads costs what they sweep, most of it pixels that a slanting line never touches, and each pixel's result goes through the blender one piece after another. The trial of 2026-12-26 on an L4 at 1080p, twelve scenes, against that raster: 10,000 threads that go 20 px within the shutter .91 ms for 2.55, dense curves of 213,000 pieces 4.9 ms for 9.9, at rest .5 for .74; the light of the picture within .8 % in all, and no speckles at the joints of moving curves.
- **How much a piece covers** of a pixel and of a quarter of the shutter is no sum over moments: the pixel's square, the line's width and its way across itself are three boxes laid over one another, whose integral is a cubic by pieces (`lines_piece.slang`).
- **A piece's way.** `engine.lines` gives each point where its line stands on the point's cross-section at the opening, at the middle and at the close, and a piece goes from one to the next as a parabola. The pieces share a pixel by joints that go with their points. How far a line has run along itself may change from one point to the next by no more than half of the way between them (`linesAlong`, `linesSlide`), or the ends of a piece would change places where a tight curl goes farther than it is wide. A piece whose joints or ends go otherwise than evenly, by more than half a pixel, or that turns round, is laid as two or four times of the shutter with a record each.
- **Four parts of the time.** What a line covers is kept for each quarter of the shutter. Two lines that pass one after the other do not hide one another then, and those that lie there together do. The pieces of one line that pass a pixel within one quarter add up to what the line as a whole covers.
- **When it is there.** Each row has a bit for each of the shutter's steps in which it is shown (`LinePoint.there`). So a spark that begins within the shutter, a row that a table has from there on, a copy that turns into another and one that goes and comes back give their pieces those parts of the time, up to four of them, and go straight on between where they are seen; a ring's closing piece is there while none of its rows is missing; and a piece that the camera passes is there until it is behind. What lies over the picture for a part of the shutter gets the lines of that part (`lineSpot`'s `during`).
- **What hides it** is `engine.solids`' to say, below. A piece is hidden for the eighths of the shutter in which something solid stands before it at the pixel, and what is transparent before it dims it.
- **What it hides** the picture's own kernels know, since they go through what the pixel shows moment by moment: they sum its light by the same quarters of the shutter, and of each a line hides as much as it covers then (`linesPass`). So a line behind a bright ball that goes past takes nothing of the ball. What the pixel shows of what lies before the line, a pane's own light or a card's, is taken off for that and put back after it (`LinedFront`): a black line behind a red pane, before blue paper, takes the blue and leaves the red as it was.
- **Among cards.** A card that is read as a picture (`moment_step.h`) is in no view and no solid thing, so a pixel with cards asks each that lies before the piece how much it lets through at that moment (`lines_lay_cards.slang`), in the order that the cards have in that half of the shutter. What comes through glass or a card takes of a line's light only: of what lies behind it the line hides as much as before. A drawn card lies over the look, so of a line of light behind one that lets half through, half is shown of what the look makes of all of it (`LineSpot::sent`). A line behind cards that let less than 1/1024 through is dropped.
- **A frame without lines pays nothing for them.** The lookup's kernels know of lines by a constant that is fixed as a pipeline is made (`kLines`, `with_lines`): asked at run time, the code alone made a blurred frame's picture 0.4 ms slower on an L4 at 1080p.
- **Its glow.** Bloom and halation begin from a view, and no view has the lines: `engine.finish.source3d` reads `engine.lines.drawn` beside it, and adds what they glow along all of their way.

**What a frame costs** (2026-12-27, an L4 alone at 1080p, whole films by `pld-source-2d`, ms a frame; the strips are what tiles replace):

| Scene | without lines | strips | tiles |
|---|---|---|---|
| 10,000 threads of rain, each 20 px within the shutter | 1.6 | 15.5 | 3.5 |
| field lines round moving solids | 2.8 | 16.1 | 7.9 |
| dense curves, 213,000 pieces | 1.6 | 90.1 | 15.5 |
| a lit stage with solids, its lines behind and before them | 6.2 | 14.2 | 9.6 |
| that with axes, ticks and a grid too, which lie on one another | 6.2 | 15.3 | 10.5 |
| that with panes of glass | | 15.0 | 10.6 |

The rain's own passes take 1.2 ms: 1.0 to lay the pieces, .2 to set, file and order them; the rest is the look-up of a picture that would else be none. On the stage a pixel's solids take .9, which the lines share with whoever else asks, and the picture's kernels .8 more than without lines. Dense curves spend 11.3 of their 15.5 in laying.

Known there, each rare or a pixel wide:

- What is transparent at a pixel lies wholly before a line or wholly behind it, and has one depth a pixel, so at its edge it dims a line up to a pixel early. At a solid thing's edge the pixel's places share one line, which a wide dark line behind a bright wall shows as a pixel a little too dark.
- Two different lines that pass within the same quarter of the shutter are laid over one another as if there together, which makes the middle of a dense, fast fan a little dim. Of the three pictures (lines that are light, lines that are shown, strands) each lies over the farther ones by its mean of the shutter. In a tile that moves as one together with what is transparent before it a line hides by its mean too.
- A piece that is behind the camera in the middle of the shutter is not drawn for the part in which it was before it.
- Where a row is missing for a part of the shutter, the ends beside it are cut square for that time and stand where the whole line crosses their cross-sections, not at the rows' own places; and a row that is there alone meanwhile does not show as a point of its own.
- Two pieces of which one swings by more than some 25 degrees within half of the shutter and the other keeps still share their joint by two planes, which leaves a thin wedge.
- A pixel with cards has one distance for all of its lines, by which they lie before a card or behind it in what they hide.
- Under an overlay that changes within the shutter a line has its light by quarters of it, and what hides it as the mean of its way past the pixel.
- Of a shutter of more than 32 steps two or more share a bit of `LinePoint.there`.
- A line that goes by behind glass, in a tile that moves as one with the glass or among cards, takes the glass's own light from the first view, so that light isn't blurred there.
- Which of two pieces lies over the other goes by one number a piece. Where long pieces of many colours cross in chains at one depth, no such number is right for every crossing.

### A line's own glow

`glow=True` or `glow=P.Glow(...)` on a line in space is the same word as on a 2D stroke and gives the same look at the same size in the picture. In 2D that look is two blurred pictures of the stroke, added in encoded values. In space it has to be light: added before the finish, hidden place by place by what stands in front, dimmed by glass, and carried by the shutter with its line.

- **How bright.** On black a glowing line shows what 2D's formula says for a stroke of its width, opacity, length and strength, by channel; the light is what the look must be given for that. So two glows add as light does, and on a ground that isn't black a glow shows less than 2D's: on a dark navy .34 where 2D has .46. Against 2D's formula, on black, the tests' worst is .035 of an encoded value.
- **One halo for the whole shutter** (`engine.lines.halo`, `lines_halo.h`, `shaders/view3d/lines_halo.slang`). Every piece is laid as a few wide Gaussians into grids whose cells are as coarse as the Gaussian allows, each level twice as coarse as the one before; they are blurred, added up and read smoothly. The Gaussians are counted first and then written in the order of their points, for sums of floats go by their order and a frame is to be the same each time it is drawn. Beside the light each cell keeps how near the line is whose glow it is, how much that varies, and where it stands in the picture. A piece that moves is one splat however far it goes: how long its glow is over a place has a closed form. Against the mean of 40 still pictures that is .004 off in motion and .011 where a line turns; past white, where a picture of each moment is cut off at white, .14.
- **What hides it.** A place of the picture asks what solid thing stands there, carries that thing's surface to where the light comes from by its lean, and hides as much of the light as comes from behind it, softly over .3 of the glow's own size in the scene. So a line on a floor, or just before a ball, keeps its whole glow, and a wall before it cuts the glow off at the wall's edge.
- **In a moving frame** it is the sixth picture of `engine.lines.drawn.glow`, a second kind of `engine.lines.drawn` that is there only where something glows, so a frame without a glow has the nodes and kernels that it had. **Still, and step by step,** it is light in the view's air (`airSum`), before surfaces, glass and cards.
- **A glow alone.** `Lines.glow` is `Own` (each row's colour, light and opacity), `Alone` (the same, with nothing drawn of the line itself) or `Stated` (`GlowColor`); `GlowSize` and `GlowStrength` are properties, as they animate. A list of glows is one line for each further glow, `Alone` or black and covering nothing, that the drawing passes over (`LINE_DARK`).

**What it costs**, on an L4 at 1080p with an open shutter: ten thousand threads that fall and all glow take .6 ms more than the same without a glow (.34 to draw the splats, .16 to count, blur, add up and ask, .07 for the glow's picture), and their whole frame 3.4 ms. A frame whose lines don't glow costs what it did: the stage 8.7 ms where it had 8.6, the field 7.4 where it had 7.3.

**Where it ends.** The glow is drawn round the line and lights nothing: not the wall behind it, not the floor. No mirror shows it, as none shows a line. What should light the room is a thing with a size: a tube with `emission_strength=`, and along it a line with a glow for the light round it in the picture. From the 55th landing such a tube lights what is round it as the frame is drawn, with a soft shadow (`3d-light`: a tube 5 mm across, 6 cm before a wall, shows its soft outline on it all along; 5 to 8 ms a frame on an L4 as yet). Before that, and for a room's light in all, the measured light holds: at most 64 places, right for the room, a soft blotch on a wall close to a thin tube. Strip lamps along the tube do it there, and steer its light apart from its look.

**Known there:**

- Two lines at one place of the picture at different distances have one mean distance and its spread, so what stands between them hides a part of both glows.
- A frame has one glow, the mean of its whole shutter, and what hides it is a mean too. So a spark that is there for the first half of the shutter only, under a label that is there for that half as well, leaves half its glow where the label no longer is.
- `white=` lays a white line over the line, so one that is half transparent hides a little more with it than without (.66 for .5 at `white=.65`); 2D's doesn't.
- Past strength 2 or so the glow at a line's ends is up to .15 off 2D's, and a short line that flips through no length at all up to .10 while it does.
- Some pixels inside the rim of a round thing before a glow there may be a very faint edge.
- A frame that moves, with something in its air and a line that glows, is drawn at every step of its shutter, right and slow, and its author is told so (`ShutterRefuses::AirGlow`). From two views `engine.air.before` lays the air over the lines alone. For the glow it needs the picture's light times what the air leaves on the way to its lines, and so the lines' distance in both of the glow's pictures; and `linesLaid` has to know how much of it shown mist lets through.
- Without a finish the picture's 8 bits show as steps in a faint wide glow; the finish dithers them.
- A tube takes no glow and says so, by the two ways above; nor does a glow with `mix="linear"`.
- Metal has the halo's kernels and no picture of them yet.

### What solid stands at a pixel, for whoever is in no view

A thing that is laid over the picture has to know what stands before it: lines today, crowds of flat copies and finer things next. That question is asked by many and has one answer, so it is a product (`cpp`'s `solids.h`, `shaders/regions/solids.slang`):

- **A tile answers first** (`engine.solids.tiles`): over the whole shutter, how near the solid things are that its pixels can see, at the least and at the most. What lies before all of that, or behind it, needs no pixel's answer. Nearly all lines are decided there.
- **A pixel's own answer** (`engine.solids`) is made in the tiles that some reader asks for and nowhere else: how near the solid thing is at eight moments, each at another place of the pixel, looked up in the views as the picture's kernels look up what they show; and in the middle of each quarter how near the nearest transparent thing is and how much comes through all of them.
- **What a place sees is a surface of a view, and not the view's nearest thing in that pixel** (`surfaces.h`, which knows it of each of a pixel's samples): at an edge the nearest thing is a pixel wider than it is, and so would the hole be in whatever is laid behind it.
- **How near it is is said of its plane, in the middle of the pixel, and with it how the plane leans.** So a reader knows how near the thing is wherever he is himself. A line that is drawn on a floor lies before it by half of its width and no more, some 1/2600 of the distance at 1080p; at one of a pixel's places instead of at the line the floor is nearer by more than that, and the line comes out in pieces.
- **Only the tiles that somebody asked for have room**, 32 bytes a pixel and 16 more where something is transparent, at first for a quarter of the picture; a frame that asks for more is drawn again, and those after it have the larger room. So near is kept to 16 bits, evenly by its logarithm between what is nearest and what is farthest in the tile: a half would be too coarse for the floor.
- **A reader knows the question and not who answers**: distances are one over the distance along the view, which depends on no view's depth range, and the form says nothing of two views. Another way to look a shutter up gives the same forms.
- **It is not a list of layers.** What is transparent is one layer here, as in the picture's own lookup, and a card that is read as a picture is no solid thing. Whoever is laid between two panes, or among cards, goes through those in the order of the layers.
