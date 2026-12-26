# Lines in space and points of light

> **Parent:** `C12`'s [3D picture](2026-12-24-c12-3d-picture-design.md), section 3. Measured beforehand in [the study of the form](../ledgers/2026-12-25-3d-picture-study-lines.md), which says how a line is drawn and why. Owner: `C12-lines-3d`. The record is settled with the schema's owner and with `C3` (2026-12-25); what an exact picture of it is, [C9's definition](2026-12-24-3d-light-definition.md) says ("Lines and points in space"). Status: built, reviewed, offered for the 52nd.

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
}
```

`PropertyId.MotionBlur`, 1 wide: *the share of the shutter, about its middle, that the node is seen for: 1 as filmed, 0 sharp. What it sends is still the whole shutter's: only the way is shorter. Base 1; held between 0 and 1.* It names no line, since layers at a distance take it too.

The table holds every number. A curve by formula is a table with a Formula column of the row; points are a Constant column, a simulation a Sampled one, ten thousand arcs one table and one node.

**Refused by name** (`LINES_INVALID`): a table or a column that there is not; a column of another kind or width than named above; no `place`; `closed` with `dots`; `light` on a drawn one; a `most_smear` below 0 or no number; more than 2^20 rows, those of every copy counted. A frame whose lines have more than that together is refused as it is drawn, by the numbers of all of them. **Not drawn yet** (`NOT_DRAWN_YET`, by the package's check at the build): `casts_shadows`, a `BaseColor` over 0 on a line of light, a Lines under a `Copies` whose rows give it a colour.

**Words for authors** (`C3`): `P.Curve3D(f)` is a drawn line with `stroke_width=4`; `emission=` makes it light; `thickness=` a tube, as today. `blend="plus"` or `"screen"` writes `covers = false`. `motion_blur=` is the property; a drawn line has `most_smear = 3` by itself, light has none. `along` is the length wherever it is known, or `Create` runs unevenly along a curve by formula.

## How a picture takes them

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

A moving frame on Vulkan is drawn from two views and not from eight steps (`engine.shutter`, `engine.shutter.lookup`). None of those views has the lines. A line's place at a moment is known, so it needs no view of its own: each piece is drawn **once for the whole shutter**, and what hides it at a moment is looked up in the views, as the picture itself is (`cpp`'s `lines_step.h`, `shaders/regions/shutter_lines.slang`).

- **A piece's way.** `engine.lines` gives each point where its line stands on the point's cross-section at the opening, at the middle and at the close, and a piece goes from one to the next as a parabola. The pieces share a pixel by joints that go with their points. How far a line has run along itself may change from one point to the next by no more than half of the way between them (`linesAlong`, `linesSlide`), or the ends of a piece would change places where a tight curl goes farther than it is wide.
- **Four parts of the time.** What a line covers is kept for each quarter of the shutter. Two lines that pass one after the other do not hide one another then, and those that lie there together do. The pieces of one line that pass a pixel within one quarter add up to what the line as a whole covers.
- **When it is there.** A row that is shown for a part of the shutter (a spark that begins in it, a row that a table has from there on, a copy that turns into another) gives its pieces that part of the time, by the shutter's steps, and goes straight on from where it is seen; and a piece that the camera passes is there until it is behind. What lies over the picture for a part of the shutter gets the lines of that part (`lineSpot`'s `during`).
- **What hides it.** While a line passes a pixel, the views are asked at several moments what is there: how much of the line is seen, how much of its light comes through glass, and how much of all that the pixel shows meanwhile is of what the line hides. So a line behind a bright ball that goes past takes nothing of the ball.
- **Its glow.** Bloom and halation begin from a view, and no view has the lines. `engine.shutter.lookup.lined` gives the lines' pictures out beside its own, and `engine.finish.source3d` adds what they glow, along all of their way.

Known there: what is transparent at a pixel lies wholly before a line or wholly behind it; lit views keep one depth a pixel, so at the edge of a solid thing a line may end up to a pixel early; two different lines that pass within the same quarter of the shutter are laid over one another as if there together, which makes the middle of a dense, fast fan a little dim; a piece that is behind the camera in the middle of the shutter is not drawn for the part in which it was before it; a row that goes and comes back within one shutter shows meanwhile, and one that is there while its neighbours on the line are not does not show as a point of its own. Under an overlay that changes within the shutter a line has its light by quarters of it, and what hides it as the mean of its way past the pixel.
