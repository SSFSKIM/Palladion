# C3 against Manim CE: the registered tasks

Registered 2026-12-22, before any Palladion side was written. The comparison and its six criteria are in the C3 plan ("First aim"). An author who has never seen the Palladion SDK wrote the descriptions, revisions and checks from the Manim code alone: 21 scenes are all of Manim CE 0.20.1's own example gallery except 3D and boolean shapes, and 15 were drawn from the owner's lessons by a seeded random rule over eight families (seed 20261222, one scene per lesson). Do not swap a task because it goes badly.

For each task a Palladion author gets the description only; the revision is given after that script is frozen. The CE original already exists; another author makes the same revision to it. An author reads neither this file nor the other side's code.

36 tasks: 1–21 from Manim Community Edition's example gallery at v0.20.1 (code in `gallery/`), 22–36 drawn at random from the owner's lessons.

**Conventions for every task.** The frame is 14.22 wide by 8 high, origin at the centre, x right, y up; positions are frame units unless a task says "axis units". Background black, drawing white, unless stated. A move takes 1 s and eases in and out unless stated; "steadily" means constant speed. "Turn" is anticlockwise unless stated. Fonts, exact line widths, and unspecified placement are the author's choice; text must be legible and overlap nothing unless stated. Positions may be off by 0.05 units and times by 0.1 s, except in tasks 22–36, where times come from narration and may be off by 0.5 s if the order holds. Times are measured from the scene's start. "Before" facts test the original, "after" facts the revision; unmarked facts test both.

## 1. Logo of overlapping shapes
Family: geometry. Source: gallery `ManimCELogo` (still).

**See.** On a pale background (#ece6e2), four filled flat shapes overlap. From back to front: an upright equilateral triangle (#e07a5f), a square (#525893), a circle (#87c2a5), a blackboard-bold letter M (#343434). Before the whole is centred, the circle has radius 1 and centre (−1, 0); the square has side 2 and centre (0, 1); the triangle's corners lie 1 from (1, 0); the M is about 2.4 high with centre (−2.25, 1.5). The whole group is then centred in the frame. The colours are the design.

**Stays true.** Relative positions, sizes and stacking order.

**Revision.** "I need the light and dark versions side by side." Split the frame into two equal halves, the left pale (#ece6e2), the right dark (#343434). Each half holds the whole logo at the same size, centred in that half. In the dark half the M takes the pale colour; everything else is unchanged.

**Check.**
- Circle to square centre: (1, 1); circle to triangle's (1, 0) point: (2, 0), at the drawn scale.
- Where circle and square overlap, the circle's colour shows; where square and triangle overlap, the square's.
- The bounding box of all four shapes is centred: before in the frame, after in each half.
- After: matching points of the logos differ by exactly (7.11, 0).
- After: no part of a logo crosses x = 0.

## 2. Braces measuring a segment
Family: geometry. Source: gallery `BraceAnnotation` (still).

**See.** Dots at (−2, −1) and (2, 1), joined by an orange segment. A curly brace lies below the segment, spanning its horizontal extent, with the words "Horizontal distance" beneath. A second brace runs parallel to the segment on its upper-left side, spanning its full length, with the formula x − x₁ beside its middle.

**Stays true.** Each brace spans exactly what it measures and stays clear of the segment; labels sit outside the braces, upright.

**Revision.** "Make it move so they see the two lengths differ." After 1 s, the right dot moves in a straight line to (3, 2) in 3 s. Segment, braces and labels follow throughout. Each label now ends with its current length to two decimals, for example "Horizontal distance = 4.00". Hold 1 s.

**Check.**
- Horizontal brace length: 4.00 before; 5.00 at the end.
- Sloped brace length: √20 = 4.47 before; √34 = 5.83 at the end.
- After: when the right dot is at (2.5, 1.5), the readings are 4.50 and 5.15.
- The sloped brace is always parallel to the segment: slope 1/2 at the start, 3/5 at the end.
- The horizontal brace stays horizontal and below both dots.
- No label touches a brace or the segment in any frame.

## 3. A vector on a grid
Family: matrices and linear maps. Source: gallery `VectorArrow` (still).

**See.** A square grid with one-unit spacing fills the frame, its two axes brighter. A dot marks the origin with "(0, 0)" just below it. An arrow runs from the origin exactly to (2, 2), with "(2, 2)" just right of its tip.

**Stays true.** Arrow ends lie on grid points; each label names the point it sits beside.

**Revision.** "Use it for adding vectors." Hold the original 1 s. Then draw a second arrow, in another colour, for (−3, 1), starting at the first arrow's tip (1 s). Then draw the sum from the origin to where the second arrow ends, in a third colour (1 s). Label its tip with its coordinates. Then in 2 s the second vector slides, without turning, until it starts at the origin, while a copy of the first slides to start at the second's tip, completing the parallelogram. Hold 1 s.

**Check.**
- First arrow: (0, 0) to (2, 2), with no gap at either end.
- After: second arrow first runs (2, 2) to (−1, 3); the sum runs (0, 0) to (−1, 3), labelled "(−1, 3)".
- After: at the end the second runs (0, 0) to (−3, 1), the copy (−3, 1) to (−1, 3).
- After: while sliding, both arrows keep length and direction (√10 and √8).
- After: no label is crossed by an arrow at the end.

## 4. A grey ramp in a frame
Family: data and tables. Source: gallery `GradientImageFromArray` (still).

**See.** A square picture, about 3.8 units on a side, centred. It is made from 256 by 256 numbers: in every row, column i has grey level i, from 0 (black, left) to 255 (white, right). A thin green outline surrounds it with a gap of about 0.1.

**Stays true.** Brightness depends only on horizontal position; the outline fits the picture on all sides.

**Revision.** "Show them what too few grey levels looks like." Beside the smooth picture, place a second of the same size with only 8 levels: equal vertical bands with level 255k/7 for k = 0 to 7. Each has its own green outline and a caption below: "256 levels", "8 levels". The pair is centred together.

**Check.**
- Smooth picture: level 64 a quarter of the way across, 128 halfway, 192 at three quarters (±2).
- Every column is uniform from top to bottom.
- After: the banded picture's levels are 0, 36, 73, 109, 146, 182, 219, 255 (±1), each band one eighth of the width.
- After: both pictures have the same size and the same top and bottom edges.
- After: the pictures' gap is centred on x = 0, and outlines do not touch.

## 5. A dot travels round two loops
Family: motion and transforms. Source: gallery `PointMovingOnShapes`.

**See.** A dot at the origin and a segment from (3, 0) to (5, 0). A blue circle of radius 1 grows from the origin (1 s). The dot moves to (1, 0) (1 s). It goes once round the circle, steadily, anticlockwise (2 s), then once, steadily, anticlockwise, round an undrawn circle of radius 1 centred on (2, 0) (1.5 s). Hold 1 s.

**Stays true.** During each lap the dot is exactly on its circle.

**Revision.** "Make the journey a smooth figure of eight." Also grow a second blue circle, radius 1, centre (2, 0), together with the first. The dot takes the second loop clockwise, so it does not reverse where the circles touch, at the same speed as the first. The dot leaves a yellow trail from (1, 0) onward. The segment stays.

**Check.**
- The dot is at (1, 0) at 2 s, 4 s and the end; at (−1, 0) at 3 s.
- Before: at 4.75 s it is at (3, 0), touching the segment's left end.
- After: at 4.5 s it is at (2, 1); at 5 s at (3, 0); at 5.5 s at (2, −1).
- After: its speed is π units per second on both loops, and it moves straight up just before and just after 4 s.
- After: at the end the trail covers both circles.

## 6. A square is moved, coloured, shrunk and turned
Family: motion and transforms. Source: gallery `MovingAround`.

**See.** A filled blue square of side 2 at the centre. Four steps of 1 s each: it moves 1 to the left; it turns orange; it shrinks to 0.3 of its size about its own centre; it turns 0.4 radians about its own centre.

**Stays true.** It is always a square; only the first step moves its centre.

**Revision.** "Say what is happening, and turn it before you shrink it." Swap the last two steps. Below the square add the line "side = 2.00", showing the current side length to two decimals. It stays upright, horizontally centred on the square, with a constant gap of 0.3 below the square's lowest point in every frame, including while the square turns and shrinks.

**Check.**
- Centre is (−1, 0) from 1 s on; colour is orange from 2 s on.
- Final side 0.60, final tilt 22.9°.
- Before: at 3 s the side is 0.60 and the tilt 0.
- After: at 3 s the side is 2.00 and the tilt 22.9°; the lowest corner is then at y = −1.310.
- After: at 4 s the lowest corner is at y = −0.393 and the line reads "side = 0.60".
- After: the gap between lowest corner and text is 0.3 at every sampled frame.

## 7. An angle that opens and closes
Family: geometry. Source: gallery `MovingAngle`.

**See.** Two segments of length 2 share the corner (−1, 0). One is fixed, pointing right. The other makes an angle of 110° with it. A circular arc of radius 0.5 marks the angle from the fixed to the moving segment, anticlockwise, with θ outside the arc's middle, 0.8 from the corner. Hold 1 s. The angle goes to 40° (1 s), then 180° (1 s). θ turns red (0.5 s). The angle goes to 350° (1 s).

**Stays true.** Arc ends lie on the two segments; θ sits on the angle's bisector; the moving segment keeps its length.

**Revision.** "Use it for angles on a straight line." Extend the fixed segment left through the corner to (−3, 0). Mark the remaining angle, from the moving segment to that extension, with a second arc in another colour and its own label φ. Beside each letter show its size in whole degrees. The motion becomes 110° to 40° to 160° (1.5 s each), without the red step.

**Check.**
- Moving segment's far end is (−1 + 2cos θ, 2 sin θ): (−1.684, 1.879) at 110°, (0.532, 1.286) at 40°.
- θ's centre is 0.8 from the corner at direction θ/2.
- Before: at the end the arc covers 350°.
- After: the two readings add to 180 at every frame (±1 for rounding).
- After: final readings 160 and 20, with neither label touching a segment.

## 8. Two dots joined by a line
Family: motion and transforms. Source: gallery `MovingDots`.

**See.** A blue dot at (0, 0) and a green dot at (0.58, 0), joined by a red segment. The blue dot slides right to (5, 0) (1 s). Then the green dot slides up to (0.58, 4) (1 s). Hold 1 s.

**Stays true.** The segment always ends at the two dots' centres; blue moves only horizontally, green only vertically.

**Revision.** "Move them together and show me the middle." Both dots move at the same time over 3 s, green now stopping at (0.58, 3). Add a white dot always at the segment's midpoint, leaving a trail, and the segment's current length to two decimals beside the midpoint, keeping clear of the segment. Hold 1 s.

**Check.**
- Before: final segment runs (5, 0) to (0.58, 4), length 5.96.
- Before: green has not moved while blue moves.
- After: final length 5.34; final midpoint (2.79, 1.50).
- After: when both dots are halfway along, the midpoint is (1.54, 0.75) and the length 2.44.
- After: the trail is a straight line from (0.29, 0) to (2.79, 1.50).
- After: the number shown equals the distance between the dots in every frame and never touches the segment.

## 9. A row of dots moves to a target
Family: motion and transforms. Source: gallery `MovingGroupToDestination`.

**See.** Four dots in a horizontal row, 1.4 apart, at x = −1.6, −0.2, 1.2, 2.6 and y = 0. The third is red, the others white. A yellow dot waits at (4, 3). The whole row moves, rigidly and in a straight line, until the red dot lies exactly on the yellow one (1 s). Hold 0.5 s.

**Stays true.** Spacing and order in the row; the target does not move.

**Revision.** "Longer row, and turn it about the red dot once it lands." The row has six dots with the same spacing, centred at x = 0.5 on y = 0; the red one is the fourth. The target is (1, 1). After landing, the row turns a quarter turn anticlockwise about the red dot, in 1 s. Hold 0.5 s.

**Check.**
- Before: final dots at x = 1.2, 2.6, 4.0, 5.4, all at y = 3.
- After: starting dots at x = −3.0, −1.6, −0.2, 1.2, 2.6, 4.0.
- After: on landing, the dots are at x = −3.2, −1.8, −0.4, 1.0, 2.4, 3.8, all at y = 1.
- After: during the turn the red dot stays at (1, 1).
- After: finally all six have x = 1, with y = −3.2, −1.8, −0.4, 1.0, 2.4, 3.8.
- Neighbouring dots are 1.4 apart in every frame.

## 10. A box moves between terms of the product rule
Family: equations. Source: gallery `MovingFrameBox`.

**See.** The equation d/dx f(x)g(x) = f(x) d/dx g(x) + g(x) d/dx f(x) is written from left to right, centred (2 s). A thin yellow rectangle draws itself round the first term after the equals sign, 0.1 clear of it on every side (1 s). Hold 1 s. The rectangle moves to the last term, changing size to fit it with the same margin (1 s). Hold 1 s.

**Stays true.** The equation does not move; at rest the box encloses one whole term and nothing else.

**Revision.** "Now do three factors." The equation is d/dx f(x)g(x)h(x) = f(x)g(x) d/dx h(x) + f(x)h(x) d/dx g(x) + g(x)h(x) d/dx f(x), sized to fit with at least 0.5 clear at each side. The box visits the three terms in order, 1 s per move and 1 s hold at each, and finally grows to enclose the entire right-hand side (1 s, hold 1 s).

**Check.**
- At each rest the box's margin is 0.1 on all four sides.
- The box never encloses a plus sign at rest, except after the final growth.
- Before: two resting places; after: four.
- After: the last box spans from the first term's left to the third term's right, excluding the equals sign.
- Equation glyph positions are the same from the end of writing onward.
- After: total length 10 s, if writing takes 2 s.

## 11. A hand swings out and back
Family: motion and transforms. Source: gallery `RotationUpdater`.

**See.** Two segments of length 1 lie on each other, both from the origin to (−1, 0): a white one that stays, and a yellow one. The yellow one turns about the origin at a steady 1 radian per second, anticlockwise for 2 s, then clockwise at the same rate for 2 s. It rests 0.5 s on the white one.

**Stays true.** The yellow segment keeps length 1 and one end at the origin; its speed does not ease in or out.

**Revision.** "Swing further than it returns, and measure it." Out for 3 s, back for 1 s, same rate, then rest 1 s. An arc of radius 0.4 at the origin spans from the white to the yellow segment, with the current angle in radians to two decimals just outside the arc's middle. Both follow throughout; the number touches neither segment once the angle exceeds 1.

**Check.**
- At 1 s the yellow tip is at (−0.540, −0.841).
- At 2 s the tip is at (0.416, −0.909).
- Before: at 4 s the tip is back at (−1, 0).
- After: at 3 s the tip is at (0.990, −0.141) and the number reads 3.00.
- After: at 4 s, and until the end, the tip is at (0.416, −0.909) and the number reads 2.00.
- After: the number equals the angle between the segments in every frame.

## 12. A moving point draws its path
Family: motion and transforms. Source: gallery `PointWithTrace`.

**See.** A dot starts at (0, 0) and leaves a white line wherever it goes. It moves steadily anticlockwise along the lower half of the circle with centre (1, 0) and radius 1, reaching (2, 0) (2 s). Hold 1 s. It moves up to (2, 1) (1 s), then left to (1, 1) (1 s). Hold 1 s.

**Stays true.** The line ends at the dot in every frame and keeps every place already visited, with sharp corners.

**Revision.** "Close the shape and shade it." The dot goes left to (0, 1) instead of (1, 1), still 1 s, and then down to its start (1 s). On arrival the enclosed region fills with translucent blue (1 s) and its area, to two decimals, appears inside it (1 s). Hold 1 s.

**Check.**
- At 1 s the dot is at (1, −1).
- At 3 s it is at (2, 0) and the line has length π = 3.14.
- Before: the finished line has length π + 2 = 5.14 and is open.
- After: the finished line is closed, with length π + 4 = 7.14.
- After: the area shown is 2 + π/2, that is 3.57.
- After: no fill is visible before the dot returns to (0, 0).

## 13. Sine and cosine on one set of axes
Family: plots and calculus. Source: gallery `SinAndCosFunctionPlot` (still).

**See.** Green axes, x from −10 to 10.3 (10 units wide) and y from −1.5 to 1.5 (6 units high), labelled x and y, no arrowheads. The x axis has a tick at every whole number; even numbers have longer ticks and are printed. y = sin x in blue, labelled sin(x) above its left end; y = cos x in red, labelled cos(x) at its right end. A yellow vertical segment runs from the x axis to the cosine curve at x = 2π, with "x = 2π" up and right of its top.

**Stays true.** Label colours match curves.

**Revision.** "Show every place they cross." The x axis runs from −3π to 3π with ticks and labels at whole multiples of π instead of numbers. Mark every crossing of the two curves with a white dot, and drop a dashed line from each to the x axis. The mark at 2π stays.

**Check.**
- The yellow segment's top is (6.283, 1) in axis units.
- Both curves stay within −1 and 1; sine passes through (0, 0), cosine through (0, 1).
- After: exactly six crossings, at x = π/4 + kπ for k = −3 to 2: −8.639, −5.498, −2.356, 0.785, 3.927, 7.069.
- After: their heights alternate −0.707, 0.707, starting negative.
- After: no axis label touches a dashed line.

## 14. A dot rolls to the lowest point
Family: plots and calculus. Source: gallery `ArgMinExample`.

**See.** Axes, x from 0 to 10 and y from 0 to 100, labelled x and f(x), no arrowheads. The curve f(x) = 2(x − 5)² in dark red. A dot starts on the curve at x = 0. Its x moves to the curve's lowest point (1 s), and it rides on the curve. Hold 1 s.

**Stays true.** The dot is on the curve in every frame.

**Revision.** "Give it several valleys, and make sure it stops in the right one." The curve becomes f(x) = 2(x − 5)² + 20cos(2x) + 20. The dot starts at x = 10 and travels left in 3 s, over the hill between, to the lowest point of the whole curve. A dashed line from dot to x axis and the text "(x, f(x))" with current values to one decimal follow the dot. Hold 1 s.

**Check.**
- Before: starts at (0, 50), ends at x = 5, f = 0 (within 0.03 in x).
- After: starts at f(10) = 78.2.
- After: stops at x = 4.73, f = 0.16; the text reads (4.7, 0.2).
- After: the other valleys, (7.72, 15.5) and (1.74, 22.4), are not where it stops, and it never visits the second.
- After: the curve's highest value is 90, at x = 0, inside the axes.
- The dot satisfies y = f(x) at any sampled frame.

## 15. Areas under and between curves
Family: plots and calculus. Source: gallery `GraphAreaPlot` (still).

**See.** Axes x from 0 to 5 and y from 0 to 6, labelled x and y; only 2 and 3 are printed on the x axis. Over 0 ≤ x ≤ 4: blue y = 4x − x² and green y = 0.8x² − 3x + 4. Yellow vertical segments rise from the x axis to the blue curve at x = 2 and x = 3. Ten translucent blue rectangles of width 0.03 stand under the blue curve from 0.3 to 0.6, each as high as the curve at its left edge. The region between the curves from x = 2 to 3 is translucent grey.

**Stays true.** Region edges follow both curves exactly.

**Revision.** "Shade the whole region they enclose." The grey region runs from one crossing of the curves to the other. The yellow segments, and the numbers on the x axis (two decimals), move to the crossings. The rectangles now fill 0 to the first crossing, twelve of equal width. Write its area in the grey region.

**Check.**
- Before: yellow heights are 4 and 3; the grey area is 2.10.
- Before: the first rectangle's height is 1.11.
- After: crossings at x = 0.696 and 3.193, heights 2.300 and 2.577.
- After: grey area 4.67, printed as such.
- After: each rectangle is 0.058 wide; the first has height 0; the last ends at the first crossing.

## 16. Rectangles of equal area under a hyperbola
Family: plots and calculus. Source: gallery `PolygonOnAxes`.

**See.** Axes 0 to 10 both ways, 6 by 6 units, no arrowheads. Yellow curve y = 25/x for x from 2.5 to 10. A white dot on it at x = 5. A translucent blue rectangle is drawn (1 s), one corner at the origin, the opposite one at the dot. The dot's x then goes 5 to 10, to 2.5, to 5, 1 s each; the rectangle follows.

**Stays true.** Rectangle sides lie on the axes; its corner is the dot; the dot is on the curve.

**Revision.** "I want them to find the smallest perimeter." The curve becomes y = 16/x, drawn for x from 1.6 to 10. The dot starts at x = 4 and goes to 10, to 1.6, to 4, 2 s each. Beside the axes show "area" and "perimeter" with current values to one decimal. The perimeter number is green while it is below 16.1, otherwise white.

**Check.**
- Area in axis units: 25.0 before, 16.0 after, in every frame.
- Before: rectangle is 10 by 2.5, then 2.5 by 10, at the extremes.
- After: at both extremes the perimeter is 23.2; at x = 4 it is 16.0.
- After: the perimeter never goes below 16.0.
- After: finally the rectangle is 4 by 4 axis units.
- After: the number is green at the start, briefly in the middle, and at the end.

## 17. Temperature against heat
Family: data and tables. Source: gallery `HeatDiagramPlot` (still).

**See.** Axes 9 by 6 units, no arrowheads. Horizontal, 0 to 40 with 0, 5, …, 35 printed, labelled ΔQ. Vertical, −8 to 32 with −5, 0, …, 30 printed, labelled T [°C]. A yellow broken line with a dot at each data point joins (0, 20), (8, 0), (38, 0), (39, −5).

**Stays true.** Every dot sits at its data values; pieces are straight.

**Revision.** "Now cool twice as much water, compared with the first." Add a second broken line in another colour, for double the mass: every ΔQ doubled, same temperatures. The horizontal axis grows to hold it, with sensible round labels that do not collide. Name the lines "1 kg" and "2 kg" beside them. Above each flat stretch, place a brace exactly as wide as the stretch, labelled with its ΔQ length.

**Check.**
- The first line's flat stretch runs from 8 to 38 at 0 °C.
- After: second line's points: (0, 20), (16, 0), (76, 0), (78, −5).
- After: braces read 30 and 60, and the second is twice as long as the first.
- After: the axis reaches at least 78, and the first line has been redrawn to the new scale.
- After: the flat stretches share the height 0 °C; braces and names overlap neither line nor each other.

## 18. The camera follows a point on a curve
Family: camera. Source: gallery `FollowingGraphCamera`.

**See.** Axes from −1 to 10 both ways (about 12.2 by 6 units) with y = sin x in blue for 0 ≤ x ≤ 3π, a white dot at each end, and an orange dot on the left one. The view closes in on the orange dot, twice as large (1 s). The orange dot travels steadily along the curve to its right end (1 s), always at the centre of the view. The view returns to the whole picture (1 s).

**Stays true.** The orange dot is on the curve; magnification is constant while following.

**Revision.** "Bigger wave, slower, and show the slope." The curve is y = 2 sin x and the trip takes 5 s. A yellow tangent segment, always 1.5 units long, rides centred on the orange dot. During the trip the slope's value, to one decimal, stays in the view's upper right corner at constant apparent size; it is absent in the two whole views.

**Check.**
- While following, the view is 7.11 wide and centred on the dot.
- The dot starts at (0, 0) and ends at (3π, 0) in axis units.
- First and last frames show the same view.
- After: slope shown is 2.0 at the start, −2.0 at the end, 0.0 at each peak and trough (x = π/2, 3π/2, 5π/2).
- After: peaks reach 2 and the trough −2 in axis units.

## 19. A magnifier over a picture
Family: camera. Source: gallery `MovingZoomedSceneAround`.

**See.** A picture 14 by 7, centred: two rows of four grey cells, levels 0, 100, 30, 200 above and 255, 0, 5, 33 below (edges sharp or blended). A white dot at (−2, 2). A purple rectangle 1.8 by 0.3 appears round the dot with "Frame" below (1 s). A red-bordered panel, 6 by 1, showing what the rectangle covers, flies from it to centre (3.6, 2) (1 s); "Zoomed camera" fades in below (1 s). Then, 1 s each with a 1 s hold after: both rectangles become half as wide and 1.5 times as high while the words fade; the panel doubles in size; the purple rectangle moves down 2.5. The panel flies back into it; both vanish.

**Stays true.** The panel always shows the rectangle's live content.

**Revision.** "Tour the edges between cells." No size changes. The panel rests at the bottom centre, 6 by 1. The rectangle visits the three edges of the upper row, centred at (−3.5, 1.75), (0, 1.75), (3.5, 1.75): 1 s moves, 1 s holds. Then the return as before.

**Check.**
- Magnification: 3.33 when the panel opens; before, 6.67 after doubling.
- Before: the rectangle ends centred at (−2, −0.5).
- After: panel halves read 0|100, 100|30, 30|200 away from the blend.
- After: panel never covers the purple rectangle at rest.
- The panel shows the dot only while the rectangle covers it.

## 20. Titles, a formula and a bending grid
Family: motion and transforms. Source: gallery `OpeningManim`.

**See.** "This is some LaTeX" is written above Σ(n=1 to ∞) 1/n² = π²/6, which fades in from above (2 s). The title becomes "That was a transform" in the upper left corner while the formula's symbols drop and fade in turn (1 s). A one-unit grid with axes draws itself across the frame (3 s), while a larger "This is a grid" replaces the title. Every point (x, y) of the grid moves to (x + sin y, y + sin x), lines bending smoothly (3 s). The title becomes "That was a non-linear function applied to the grid" in two lines, same corner (1 s). Hold 1 s after every step.

**Stays true.** Titles stay legible on top of the grid.

**Revision.** "Let them follow one point and one square, then undo it." With the grid, show a yellow dot P at (2, 1) and the shaded unit square with corners (0, 0) and (1, 1). The bending carries both. After the last title, undo the bending (3 s).

**Check.**
- The grid line crossing at (1, 1) goes to (1.841, 1.841); (0, 0) stays.
- After: P goes to (2.841, 1.909), and its label follows, upright.
- After: the square's corners go to (0, 0), (1, 0.841), (1.841, 1.841), (0.841, 1); its edges follow the bent grid lines.
- After: finally the grid is straight and P is at (2, 1).

## 21. A turning point draws a sine curve
Family: plots and calculus. Source: gallery `SineCurveUnitCircle`.

**See.** Axes: y = 0 from −6 to 6, and x = −4 from −2 to 2. π, 2π, 3π, 4π are printed below x = −1, 1, 3, 5. A yellow dot starts at the rightmost point of a circle, radius 1, centre (−4, 0), and goes round steadily anticlockwise, a quarter turn per second. A blue radius joins centre and dot. A curve grows from (−3, 0): its tip moves right 1 unit per second at the dot's height, joined to the dot by a thin yellow line. This runs 8.5 s; hold 1 s.

**Stays true.** The joining line is horizontal; the drawn part of the curve does not change.

**Revision.** "Draw the cosine as well, and stop after exactly two turns." It stops at 8 s. A second curve, in another colour, has at each moment the height cos(angle): the dot's signed horizontal distance from the circle's centre, shown as a segment inside the circle in the same colour. Name both curves.

**Check.**
- At t seconds the dot is at (−4 + cos(πt/2), sin(πt/2)); the sine tip is at (−3 + t, sin(πt/2)).
- The sine crosses y = 0 above π, 2π, 3π, 4π.
- Before: the final tip is (5.5, 0.707).
- After: the cosine starts at (−3, 1) and ends at (5, 1); sine ends at (5, 0).
- After: the segment's signed length equals the cosine tip's height.

## 22. Harmonics of a clamped string
Family: fields and waves. Source: ap2-u14c03 `S08_StringHarmonics` (48 s).

**See.** Opens on a clamped string, x −6 to 6, vibrating in four loops (±1.2, 0.3 per second), nodes red; the end ones are ringed (3.3 s). It fades (8 s). On the left, clamped strings of equal length L (x −6.3 to 0.3) appear at y = 2, 0, −2 at 8.8, 17.3, 19.9 s, vibrating: height 0.5 sin(nπs/L) cos(2π·0.4n·t) for n = 1, 2, 3, s measured from the left end. Beside each, n and L = ½λ₁, 2/2 λ₂, 3/2 λ₃. A brace marks L under the first (12–17 s). At right: L = nλₙ/2, boxed (21.7 s); "v same for every n" (27.9 s); these become λₙ = 2L/n and v = fₙλₙ, giving fₙ = nv/2L, boxed (34.8 s). Names "1st harmonic (fundamental)", "2nd", "3rd", then fₙ = nf₁ (40.7 s). Fade.

**Stays true.** Clamps and nodes never move; all strings share one clock.

**Revision.** "The narration says four times; show the fourth." Add the n = 4 string, with label, relation 4/2 λ₄ and name, at 21.7 s; delay everything after by 2.5 s. The four strings are equally spaced.

**Check.**
- Node counts: 2, 3, 4, and after 5, equally spaced.
- Frequencies 0.4, 0.8, 1.2, and after 1.6 per second.
- All strings are at full swing together every 2.5 s.
- After: no string swings into a label.

## 23. Light slows down in water
Family: fields and waves. Source: ap2-u13c02 `S02_Speed` (46.8 s).

**See.** A "vacuum" track from x = −4.6 to 6.4 at y = 2.3. A pulse runs 3 units along it (1.7 s); "c = 3.00×10⁸ m/s" (5.4 s). A blue "water" strip appears below at y = 0.2 (6.1 s). The pulse resets; two pulses start together (10.4 s), the upper at 1.8 units per second, the lower at 1.8/1.33, leaving trails. When the upper reaches the end: "v = 2.26×10⁸ m/s", and a brace over the lower trail, "0.75 as far". The race shrinks to 75% at the top (19.8 s). "index of refraction, n = c/v" with "speed in vacuum" (yellow) and "speed in the material" (blue); worked line v = c/1.33 = 2.26×10⁸ (27.2 s). Table of n: water 1.33, glass 1.50, diamond 2.42 (35.4 s), then vacuum 1 and air ≈ 1.00 above them, with n ≥ 1 (37.4 s).

**Stays true.** Distances covered are always in ratio 1 : 1/n.

**Revision.** "Race glass as well." Add a third lane, n = 1.50, with its own speed and brace "0.67 as far". It starts and shrinks with the rest; everything stays in the frame.

**Check.**
- The race lasts 6.11 s.
- At its end the pulses have gone 11, 8.27, and after 7.33 units.
- After: glass speed 2.00×10⁸ m/s.
- After shrinking, ratios are unchanged and braces are gone.
- Table order is by increasing n.

## 24. A Hermitian matrix and its real eigenvalues
Family: matrices and linear maps. Source: linalg-u7c01 `S04_Hermitian` (60 s).

**See.** "Aᵀ = A, symmetric" becomes "Aᴴ = A, Hermitian" (4.6 s), H in yellow throughout. A = [2, 3−3i; 3+3i, 5] is written at left (10 s). A dashed diagonal is drawn; a copy of 3−3i flies along an arc onto the lower-left entry, becomes 3+3i in yellow, and merges with it (11.4–19 s). Boxes mark the diagonal entries, "real diagonal" (19.6 s). At right, "eigenvalues are real" (24 s); (xᴴAx)ᴴ = xᴴAᴴx = xᴴAx, its first part introduced alone as "1 by 1" (29–38 s); ⇒ xᴴAx is real (40 s); Ax = λx ⇒ xᴴAx = λ xᴴx (43.5–49 s), braces "real" and "real, > 0" (51 s); ⇒ λ is real (54 s). Under the matrix, λ₁ = 8, λ₂ = −1 (55 s). Fade.

**Stays true.** The matrix does not move; lines of the argument stay visible.

**Revision.** "One pair isn't convincing. Use a three by three." A = [1, 2i, 1−i; −2i, 3, 1+i; 1+i, 1−i, 4]. All three upper entries cross the diagonal in turn, each becoming its conjugate. Three diagonal boxes; three eigenvalues.

**Check.**
- Each entry equals the conjugate of its mirror image.
- Eigenvalues before: 8, −1. After: 5, 4, −1.
- Eigenvalue sum equals the diagonal sum: 7, then 8.
- Each flown copy lands centred on its mirror entry.
- After: matrix and argument do not overlap.

## 25. Gram–Schmidt's receipt: A = QR
Family: matrices and linear maps. Source: linalg-u3c03 `S08_Receipt` (50 s).

**See.** Colours: a's blue, q's green, subtracted shadows orange, lengths pink. Top: "shadows subtracted: q₁ᵀa₂ = 4, q₁ᵀa₃ = 2, q₂ᵀa₃ = 1"; "lengths divided by: ‖a₁‖ = 5, ‖v₂‖ = 2, ‖v₃‖ = 2" (3.1 s). The numbers fly down into a₁ = 5q₁ (10.2 s), a₂ = 4q₁ + 2q₂ (11.6 s), a₃ = 2q₁ + 1q₂ + 2q₃ (14 s). Below: A = [4 2 1; 3 4 2; 0 0 2] = Q R, Q = [.8 −.6 0; .6 .8 0; 0 0 1] (17.6 s). Each equation's coefficients fly into R's matching column: R = [5 4 2; 0 2 1; 0 0 2], zeros last; these are shaded (26 s). Notes: "a₁ finished before q₂, q₃ existed", "a₂ … before q₃ existed" (27.5 s). A staircase outlines R's upper triangle (31 s). "A = QR: the receipt" (37 s); "R = QᵀA (because QᵀQ = I)" (42 s).

**Stays true.** Each number keeps its colour and value.

**Revision.** "Use different vectors": a₂ = (5, 10, 0), a₃ = (1, 7, 3); a₁ stays. Everything computed follows.

**Check.**
- After: shadows 10, 5, 5; lengths 5, 5, 3.
- After: R = [5 10 5; 0 5 5; 0 0 3]; Q unchanged.
- Q times R equals the A shown.
- The outline encloses exactly six entries.

## 26. Kepler's third law from a table
Family: data and tables. Source: ap1-u2c06 `S12_KeplerPayoff` (46.7 s).

**See.** A satellite, with velocity arrow and pull arrow F_g toward the planet, circles steadily (9 s per turn, radius 2.3, centre (−3.6, −0.2)); boxed T² = (4π²/GM) r³ at right. In 2 s the orbit, still running, shrinks to 0.38 size at (−5.5, 2.6); the box moves to the top. GMm/r² appears with m struck through (3.2 s). A small square joins the orbit, a quarter turn behind (5 s). At 18 s the struck formula leaves and a table opens: planet, r (AU), T (yr), T²/r³. Rows appear from 28 s, about 0.6 s apart: Mercury 0.387, 0.241; Venus 0.723, 0.615; Earth 1.000, 1.000; Mars 1.524, 1.881; Jupiter 5.203, 11.86; Saturn 9.537, 29.46; last column 1.00, boxed in yellow (32 s); "Kepler's third law: T² ∝ r³" below (37 s). Fade.

**Stays true.** Arrows follow the satellite; pull points at the planet, velocity along the orbit.

**Revision.** "Finish the solar system." Add Uranus 19.19, 84.02 and Neptune 30.07, 164.8. The square now circles closer in, on its own ring, completing exactly two turns for the satellite's one.

**Check.**
- Every row's T²/r³ rounds to 1.00.
- Before: the square lags by 90° always.
- After: the inner ring's radius is 0.63 times the outer.
- After: eight rows, boxed column covering all; table, caption and inset do not overlap.
- The satellite always makes one turn in 9 s.

## 27. Why elimination
Family: equations. Source: linalg-u1c02 `S01_Hook` (34.2 s).

**See.** Three equations are written in turn (2.4 s), aligned by unknown, right sides green: x + 2y + z = 2; 3x + 8y + z = 12; 4y + z = 2. At right, x = 2 − 2y − z in grey (5 s), with a curved arrow to the second equation (6.6 s); both fade (8.5 s). The system shrinks to 55% in the upper left while small grey numbers, 24 rows of 40, fill the frame behind it from the top (9.7–13 s). They fade; the system returns (13.5–16.5 s). "the same moves, every time" (17 s), "and it can tell when there's no single answer" (20 s). Both give way to "elimination" (24 s); below it, "each step →" and the matrix [1 0 0; −3 1 0; 0 0 1], −3 in orange (30 s).

**Stays true.** Alignment by unknown.

**Revision.** "Let the substitution really happen." After the arrow, the second equation is replaced by its result, 2y − 2z = 6, its terms in their own columns; delay the rest by 3 s. The changed system is the one that shrinks and returns.

**Check.**
- (x, y, z) = (2, 1, −2) satisfies every equation shown.
- After: equation two has no x; its other terms align with the other equations'.
- The system before shrinking and after returning coincide.
- No background number shows through the small system.

## 28. Running differentiation backwards
Family: equations. Source: calcab-u6c05 `S01_Hook` (40.7 s).

**See.** ∫ₐᵇ f(x) dx = F(b) − F(a) is written at the top and stays (3 s). F(b) is briefly outlined in gold (6 s). At 13.7 s, F(x) = x² (blue, left) and f(x) = 2x (gold, right) appear, joined by a white arrow, left to right, labelled d/dx. The right cell pulses (16 s), then the left (19.4 s). Two flashes run along the arrow (22.3 s). An orange curved arrow draws below, from the right cell back to the left (28 s), labelled ∫ ? dx. The left cell becomes F(x) = ? in orange (30.3 s). At the bottom: "the theorem says any antiderivative will do" (34.7 s).

**Stays true.** Arrows start and end at their cells; nothing touches the top line.

**Revision.** "Show that you can go on differentiating." Three cells in a row: x³, 3x², 6x, with two d/dx arrows; name them F(x), f(x), f′(x). Flashes run along both arrows in order. Two orange return arrows, the right one first. Then the two left cells become question marks, middle first. The row is centred and evenly spaced.

**Check.**
- Each cell is the derivative of the one to its left.
- Before: one forward and one return arrow; after: two each.
- Return arrows point left, below the cells; forward ones point right.
- After: the rightmost cell alone never changes to a question mark.
- The closing line overlaps no arrow.

## 29. Conjugate acid–base pairs
Family: networks and diagrams. Source: apchem-u4c04 `S07_Conjugates` (46.3 s).

**See.** NH₃(aq) + H₂O(l) ⇌ NH₄⁺(aq) + OH⁻(aq); below the first two "base" (blue) and "acid" (coral); a dashed pink arc from water's H to NH₃. Above, a circular lens shows jostling molecules: water, one ammonium, one hydroxide. The ammonium's nearest H, ringed pink, crosses to the hydroxide (about 5–8 s); both charges vanish. A second arc joins NH₄⁺ to OH⁻ (10 s), labelled "acid", then "base". All labels pulse (16.7 s). Lens and arcs fade (22 s). A purple bracket above joins NH₃ and NH₄⁺; a green one below joins H₂O and OH⁻; each says "one proton apart" (24, 27 s). Title "conjugate acid–base pair" (29 s); it leaves, and the block rises (38.7 s). Below: HCl(aq) + H₂O(l) → H₃O⁺(aq) + Cl⁻(aq), green bracket HCl–Cl⁻ below, purple H₂O–H₃O⁺ above. Fade.

**Stays true.** Labels and brackets stay with their species; atoms are conserved.

**Revision.** "Use a weak acid, fully labelled." The second reaction becomes CH₃COOH + H₂O ⇌ H₃O⁺ + CH₃COO⁻, with "acid" or "base" under all four species, brackets clearing the labels.

**Check.**
- Atoms and total charge balance in both reactions.
- Bracketed species differ by one H⁺.
- After the transfer the nitrogen has 3 H, the oxygen 2.
- After: second-reaction labels read acid, base, acid, base.
- Bracket ends sit over or under their species' centres; no bracket crosses text.

## 30. Two slits make bands
Family: fields and waves. Source: ap2-u14c04 `S03_TwoWavesOverlap` (51 s).

**See.** Orange ripples (crests bright, troughs black, wavelength 0.5, speed 1): flat waves from the left meet a barrier at x = −1; circular waves, fading with distance, leave its slit, 0.3 wide. The slit splits into two that slide to y = ±1.25 (0.3–3.3 s); brace d. White dots at the slits pulse together, once per crest (3–10.7 s). Curves of points whose distances to the slits differ by 0, ±1 wavelength draw solid orange (16 s); by ±½, ±1½, dashed grey (19.7 s). A panel recalls crest + crest = taller, crest + trough = flat (24–32 s). A screen strip at x = 5.3 fills outward from its middle with time-averaged brightness (37.7 s), the area beyond black. Field and curves fade, leaving the bands (47 s).

**Stays true.** Ripples keep moving; sources are always in step.

**Revision.** "Move the slits and let me see the bands respond." Before the final fade, the slits slide to y = ±0.75 (4 s); ripples, curves and bands follow. Hold 2 s.

**Check.**
- Solid curves meet x = 5.3 at y = 0, ±1.31; after ±2.24.
- Dashed curves meet it at ±0.65, ±2.02; after ±1.07, ±3.66 (beyond the strip's ±3.5).
- Each solid curve ends at a bright band's centre (±0.1); before, a weaker pair near ±2.76 has none.
- The bands are symmetric about y = 0.

## 31. The average payout of a die
Family: probability and counting. Source: amc10-u4c03 `S07_ExpectedValue` (41.7 s).

**See.** "how likely?" with a small disc inside a square; then "how much, on average?" (2.6 s). Six die faces in a row, $1–$6 below (5.8 s); a gold frame slides from face 1 to 6 (9.8 s). From 12 s to 19 s, 600 rolls accumulate, slowly then fast: a bar under each face grows 0.02 per count with its count below; at right "rolls:" and "average payout:" (two decimals). Rolls: `numpy.random.default_rng(25).integers(1, 7, 600)`. Then "total ≈ 100·(1+2+⋯+6) = 2100" (22 s), "2100/600 = 3.50" (28 s). These become E[X] = 1·⅙ + 2·⅙ + ⋯ + 6·⅙ = 3.5, "value × probability, added up" (29 s); "each value counts as often as it happens" (32 s). Fade.

**Stays true.** Counts, bars, rolls and average agree in every frame.

**Revision.** "Six pays twelve dollars." The last payout is $12; same rolls. Sums, average, and formula follow: total ≈ 100·(1+2+3+4+5+12), and the last term is 12·⅙.

**Check.**
- Final counts 99, 102, 98, 101, 100, 100, before and after.
- Final average: 3.50 before; 4.50 after.
- After: total 2700, 2700/600 = 4.50, E[X] = 4.5.
- After 10 rolls (4 1 6 1 2 2 4 3 1 1) the average is 2.50; after revision 3.10.
- Counts add to the rolls shown at any time.

## 32. From one coin to the disc formula
Family: plots and calculus. Source: calcab-u8c05 `S04_Formula` (83 s).

**See.** Left, axes with y = √x over 0–4, region below shaded, x axis thick yellow. At x = 2 a disc seen edge-on, an ellipse centred on the axis reaching the curve, orange radius r (2–4 s). Right: A = πr² (5 s); a brace dx, dV = πr² dx (9 s). "axis of revolution"; r becomes f(x) in formula and picture (13.6 s). 13 thin discs fill the shape (26.8 s), then 26 thinner (30.5 s), then the region alone (38.8 s). V = ∫ₐᵇ π[f(x)]² dx (42 s), boxed (47 s); a, b under 0 and 4 (50 s). "region flush against the axis" (60 s). At 71.5 s only the boxed formula stays at right, moving up; f(x) = √x below (73 s). Hold.

**Stays true.** Every disc is centred on the axis, its half-height the curve's height there.

**Revision.** "A different solid, and slide the coin." f(x) = √(4x − x²), 0–4. Before the slivers, the coin slides from x = 2 to 0.5, 3.5, and back, over 5 s, radius and label following.

**Check.**
- Coin radius at x = 2: 1.414; after 2.
- After: radius 1.323 at x = 0.5 and at 3.5.
- After: the curve is a semicircle of radius 2; height 0 at both ends.
- Every sliver touches the curve.
- Volume, if computed: 8π; after 32π/3.

## 33. The second derivative test
Family: plots and calculus. Source: calcab-u5c04 `S08_SecondDerivativeTest` (85 s).

**See.** Left: f(x) = x³ − 3x² + 2 on −1 to 3.2, orange where it bends down (x < 1), green where up; matching bars below. Right column: f″ = 6x − 6 = 6(x − 1) (violet); f′ = 3x² − 6x (4 s), then = 3x(x − 2) (yellow); f′ = 0 at x = 0, 2 (11 s). Dots at (0, 2), (2, −2) (15 s), horizontal tangents (18 s). The curve thickens near x = 2, "bottom of a bowl → local minimum" (24 s); near 0, "top of a hill → local maximum" (33 s). f″(0) = −6 < 0 (48 s), "local max (0, 2)"; f″(2) = 6 > 0 (56 s), "local min (2, −2)". The column clears for a boxed statement of the test (64 s); each line pulses with its curve stretch (73 s).

**Stays true.** Dots on the curve; tangents touch there.

**Revision.** "A curve with three critical points": f(x) = x⁴/4 − 2x² + 1 on −3 to 3. f′ = x(x − 2)(x + 2), f″ = 3x² − 4. Everything else follows.

**Check.**
- Before: colour changes at (1, 0).
- After: colour changes at x = ±1.155, height −1.22; three bars: up, down, up.
- After: maximum (0, 1), minima (±2, −3).
- After: f″(0) = −4, f″(±2) = 8.
- Tangents are horizontal; no label covers the curve.

## 34. Borrow the line
Family: camera. Source: calcab-u4c04 `S13_Payoff` (41 s).

**See.** Opens on two small panels: left, y = √x with its tangent above, "overestimate"; right, y = eˣ with its tangent 1 + x below, "underestimate". They fade (0.3 s). Axes: x 0–40, y 0–7.5. Blue y = √x (1.5–5 s), green dot at (16, 4), yellow tangent there. On top, L(x) = f(a) + f′(a)(x − a) (8 s), its parts pulsing in turn (13 s). The dot is circled, then flashes (16–20 s). The view closes in on the dot to 18 times (23–27 s), lines and dot keeping apparent thickness, rests 1.4 s, returns (3 s). "when the curve is too hard, borrow the line" between curve and formula (34.8 s).

**Stays true.** Line touches the curve at the dot; the dot is the zoom's centre.

**Revision.** "Then slide the point." After the view returns, the point moves from a = 16 to a = 4 over 4 s, the line staying tangent and clipped to the axes; a, f(a) and f′(a) are shown live. The rest follows, delayed, avoiding the line's new place.

**Check.**
- Before: line passes (0, 2) and (40, 7).
- At 18 times, curve and line are at most 0.07 apart on screen.
- After: values go 16, 4, 0.125 to 4, 2, 0.25.
- After: final line passes (0, 1), reaching 7.5 at x = 26.
- The line is never below the curve.

## 35. Sound goes through a slot at any angle
Family: fields and waves. Source: ap2-u14c02 `S08_SoundThroughSlot` (30.8 s).

**See.** A square board, side 3.1, seen obliquely at x = 0.3, stands across the direction of travel, with a slot 2.3 long and 0.26 wide, upright. (A shaken rope from the previous scene fades first; not judged.) At 2.2 s three close rows of small grey dots, 0.2 apart along x, appear across the frame through the slot. Each oscillates along x only, about its place x₀, by 0.22 sin(2π(x₀/1.8 − t)). The slot turns half a turn in the board's plane (7.3–17.5 s); the dots carry on unaffected. "longitudinal: no polarization" (17.5 s) gives way (19.4 s) to a dial with a vertical two-headed arrow, "light can be polarized", then "⇒ light is transverse" (25.4 s).

**Stays true.** Bunching travels right at 1.8 units per second, the same on both sides.

**Revision.** "Show a rope beside it for contrast." Below, a second board with an equally turning slot has a rope through it, shaken vertically: 0.6 sin(2π(x/2.4 − t)). Beyond the slot only the part of the motion along the slot survives.

**Check.**
- No dot leaves its row; displacement never exceeds 0.22.
- Neighbouring bunches are 1.8 apart.
- After: with slot angle β from vertical, the rope beyond swings 0.6|cos β|, along the slot.
- After: at β = 90° (12.4 s) the rope beyond is still; the dots are not.
- After: the slots stay parallel.

## 36. Open and closed circuit
Family: networks and diagrams. Source: ap2-u11c01 `S07_OpenClosed` (36.2 s).

**See.** A rectangular circuit, 7 by 4.2: battery (green, ℰ, + above) on the left side, switch in the top, zigzag resistor (orange) on the right, ammeter A in the bottom, reading 0.50 A below. Yellow dots, 0.6 apart, run clockwise just inside the loop at 0.9 units per second. The switch lever swings open 35° (1.2 s); at once all dots stop and the reading falls to 0.00 (0.3 s). The ammeter pulses (10.3 s); "open circuit" at right (11.6 s). The lever closes (12.8 s); dots move at once, everywhere, and the reading returns to 0.50. "closed circuit" (24.4 s), the first label dimming; "short circuit ?" in grey (25.6 s). Fade.

**Stays true.** Dots move only when the reading is not zero.

**Revision.** "Add a branch." A second equal resistor, with its own switch in series, joins in parallel with the first. The reading starts at 1.00. After "closed circuit", the branch switch opens (26 s): only its branch stops. Label this "one branch open"; "short circuit ?" follows 5 s later than before.

**Check.**
- Main switch open: reading 0.00, no dot moves.
- After: both closed 1.00, one branch open 0.50.
- After: dots per second through the ammeter equal the sum over the branches.
- After: opening the branch leaves the first resistor's flow unchanged.

## Postponed gallery scenes
- Boolean shape operations: `BooleanOperations`.
- 3D: `FixedInFrameMObjectTest`, `ThreeDLightSourcePosition`, `ThreeDCameraRotation`, `ThreeDCameraIllusionRotation`, `ThreeDSurfacePlot`.
