# Maps and globes from real borders and real places

Written 2026-12-25 by `C3-maps`. For `C3-Manim-Advisor` (the words), `palladion-architecture-design` (one record), and whoever builds on it. Status: built on `c3/maps`, lands and projections of an author's own on `c3/maps-lands`; the guide is "Maps and globes" in `docs/authoring.md`. What is still open is in the last section.

## What it is for

A film that needs a border, a route or a value by country should begin with the story and not with a day of data work. In a few lines an author gets the world, a continent or one country as ordinary drawings, flat or on a ball, and one play turns the one into the other. What the films do was looked at first (Vox on projections, TED-Ed, Johnny Harris, CaspianReport, RealLifeLore, and the science census):

- **The country the voice speaks of is the picture.** It has a strong colour, often see-through over relief, a band of its colour along the inside of its border, a soft shadow or a glow; its neighbours are quiet and pale. All of these are words that drawings here already have (`set_fill`, `shadow=`, `glow=`, `set_edge`, `blend=`), so a country has to be an ordinary drawing.
- **Lines are thin and few.** Coasts often have no line at all, since land and sea differ in tone. Borders are thinner and paler than anything the voice speaks of, drawn once and not twice, and dashed where they are disputed.
- **The view leans and travels** in one slow move and comes to rest. A globe hangs in black with a rim of air, seen from close by with its horizon across the top, as often as whole.
- **Names are few**, spaced capitals for a land and a small tag for a town, and never swim.

## What a script says

The words are agreed with `C3-Manim-Advisor` (2026-12-25): what an author animates is one word in the constructor, as attribute, in `.set` and in `.animate`, with no verb beside it.

```python
# 1. A globe turns to a country
earth = P.Globe(radius=3, look_at="Korea")
scene.add(earth)
scene.play(earth.animate.set(look_at="Brazil"), run_time=3)
scene.play(earth["Brazil"].animate.set_fill(P.YELLOW), P.FadeIn(earth.label("Brazil")))

# 2. It unrolls into a map, in one play; then the map becomes another, and a globe again
scene.play(earth.animate.set(projection="equal earth").place_in(page.area("map")), run_time=4)
scene.play(earth.animate.set(projection="mercator"))
scene.play(earth.animate.set(projection="globe", radius=3))

# 3. From the whole earth down to one country, and a flight
seoul, la = P.Place("Seoul"), P.Place(lat=34.05, lon=-118.24)
way = earth.route(seoul, la, height=.12)                      # along the great circle, lifted off the ground
scene.play(P.Create(way), P.MoveAlongPath(plane, way))
scene.play(earth.animate.set(look_at="Korea", tilt=35 * P.DEGREES, zoom=1.2), run_time=5)   # more detail comes by itself

# 4. Countries coloured by a number, with measured numbers under the borders
world = P.WorldMap("equal earth", within=page.area("map"), color_by=emissions, palette="viridis", color_range=(0, 20))
scene.play(world.animate.set(color_by=emissions_2020))
heat = world.lay(P.FieldPaint(t2m, palette="coolwarm", color_range=(-4, 4)))    # a P.Field with y the latitude and x the longitude

# 5. News in Korean: a region, one country out of it, its shape becoming something else
east = P.WorldMap(region=("Korea", "Japan", "China"), language="ko", relief=True, within=page.area("map"))
korea = east["대한민국"]                                       # or "Korea", "South Korea", "KR", "KOR"
scene.play(korea.animate.set_fill(P.RED, .6), east.others(korea).animate.set_opacity(.4))
scene.add(piece := korea.copy())                                  # off the map: an ordinary drawing, still
scene.play(piece.animate.scale(1.5).move_to(3 * P.RIGHT))
scene.play(P.Transform(piece, bar))
```

- `P.Globe(...)` is `P.WorldMap(projection="globe", ...)`: one class, and its projection is animated.
- `earth["Korea"]` is a country, `earth["Asia"]` a group of them, `earth.coast`, `earth.borders`, `earth.sea`, `earth.graticule` are its other parts. An unknown name lists near ones.
- `P.Place(name)` is a town by its name in any of 26 languages, or `lat=`, `lon=` by name, since half of all people write them the other way round. `earth.point_at(place)` is where that is in the frame, followed. `earth.pin(place, thing)` is any drawing that stands there and goes behind the globe with it, and `earth.dots(lat=, lon=, radius=, times=)` thousands of places in one `MappedPath`, thirteen points a dot, each growing when `dots.time` comes to its time. (A film of earthquakes made of plain dots at `point_at` showed those of the far side through the globe.)
- `look_at` takes a country, a group, a place or several; `zoom` 1 fits them, `tilt` leans and `roll` turns the view. The way goes up and comes down as far as the distance asks (van Wijk and Nuij's path), so a long flight doesn't race over the ground. `along=route` goes along a route at an even height instead, its corners taken in a curve, so that the end of a line that is being drawn stays in the middle. A globe that is seen whole and opens while another place is looked at opens into the whole map with that place in its middle.
- `world["Greenland"].true_size()` is a land off the map in its true shape (Lambert's equal-area projection about its middle) at the scale of the map's equator, so that lands can be laid side by side.
- `ground=` takes a picture (a file, an array, `P.GroundPicture(picture, box=)` for a part of the Earth) or numbers (`P.FieldPaint(field)`, the paint that shows a `P.Field` on any shape; on a map x and y are degrees), and `world.lay(...)` one more over it at any line. Numbers far denser than the pixels are read from copies of the field with 4 and 16 samples in one each way (`shader/coarser.py`), so that nothing flickers or makes patterns, and a pixel's work stays within what a Mac's GPU may take in one piece, on a frame as wide as 4K too; a class (`smooth=False`) has no mean, and with more than 8 samples to a pixel it is taken from some of them. `relief=True` is the light and shade of mountains over all colours.
- `borders_by="France"` is whose borders are drawn, `"control"` by who holds what. Left out, they are drawn as South Korea and most states recognise them (the owner's choice, 2026-12-25), and wherever who holds a land and whose it is differ, the line between is there, dashed.

## How it works

**The map is a drawing whose points go through a formula.** Every outline is kept once as longitude and latitude, and one formula puts a point in the frame at each moment, from a few numbers that are animated. Nothing is cut or clipped by an algorithm, and every step from globe to map is a real surface:

1. *The projection* gives flat coordinates `(a, b)` of a point: one of a list or an author's own, or a mix of two by a share.
2. *The ball.* The flat map is laid on a ball of radius `1/k`, touching it at the place that is looked at: a length along a parallel stays a length along a parallel. At `k = 1`, with the coordinates `(longitude × cos latitude, latitude)`, that is the globe exactly; as `k` goes to 0 the ball grows without end, the coordinates go over into the projection's, and the map peels open and lies flat. Every projection unrolls by this one rule. (Projections about a point are laid on by distance and direction instead: below, "Projections said once".)
3. *The camera* of the map itself: what it looks at, how near, how it leans.
4. *What can't be seen* is moved, not removed. A point beyond the horizon goes to the horizon along its own great circle, and one beyond the map's edge to that edge. A fill then ends exactly there, since what lies along the edge encloses nothing. A country that the edge divides has its outline twice, once for each side. A line has no width where its points were moved.

The trial, in 8 steps of one play, is in `~/.local/share/palladion-maps/look/unroll1.png` on the MacBook. The one case the rule leaves open is an outline round the point opposite the viewer, which would fill the whole disc. No country is large enough to reach from there to the horizon, so one that lies wholly behind is left out.

*The camera may also be the scene's own* (the schema owner's condition): perspective, place and lens of `scene.camera`, the ball a `P.Sphere`'s place and radius. Then borders, routes and names lie on a globe lit in 3D, with its clouds and air.

**The ground goes through the same formula the other way:** a shader finds for each pixel the place on the Earth that it shows (near the horizon the mean over what the pixel covers, so that relief doesn't shimmer as the globe turns; with the scene's own ball it is the `P.Sphere`'s picture instead), so the sea, the relief or a field lies exactly under the borders at any zoom, on the ball, half unrolled and flat.

How it is computed (`shader/earth.slang`, a `ShaderPaint`): the ray from the eye meets the ball, measured from the place that is looked at so that 32 bits do for a street as for the globe; from there up to eight damped steps of Newton's find the place on the sheet, the best of them kept, and for Mercator's map and an author's own they start from a polynomial fitted to the map, which has them right for cones too, at every moment of the opening. Two neighbouring points give what the pixel covers, and up to 16 looks along its longer side the mean. Checked against the formula of the borders for every projection, leaned and half opened: within 0.1 of a pixel.

**The sea's edge** is what everything on the map is cut by. It is the edge of the sheet, thrown on the horizon where it lies behind the ball, with its points close together where it passes the place opposite the eye. While the sheet doesn't reach that place, the edge goes round the disc; when it does, the edge goes round what isn't there, and the whole disc is added. Any other rule turns the map inside out for a moment in a flight over a map that is still opening.

**Why in the plane and not as solids.** Borders stay sharp at any size, one screen width at any zoom, and every word that a drawing has works on a country. The light on the ball is a picture of its own: the sea and the relief below the countries, and the light above them multiplied, which is what a lit surface of that colour gives. It stands in a page beside words like any drawing. What this can't do is stand among solids and go behind one; a ball with a picture on it (`P.Sphere`) does that.

**Detail comes with the zoom,** without a step and without levels. Each point of a border brings the error that leaving it out would make (Douglas and Peucker's order, measured on the ball, so that a border along a parallel is a curve there), and its place on the coarser line that it comes from. A second formula, `keep`, says how large an error can't be seen here now: about half a pixel of a 1080-line frame, more beyond the frame, the farther out it is. A point that is worth less isn't there; one that is worth a little more has gone part of its way from the coarser line to its own place. So nothing appears at once, two neighbours keep the same points of the line between them, and a flight from the globe to one town costs about as much in every frame. A small island comes from its middle. What lies wholly behind the globe isn't there either.

The few numbers that `keep` reads hold for a whole frame (trackers stepped once a frame while the view moves), so an outline has the same points at the opening and the close of the shutter.

## The record

One more source of a path, for the schema's owner to shape:

```
/// A path whose points are a formula of numbers that each brings with it.
table MappedPath {
  verbs:ResourceRef (id: 0);   // a PathVerbs
  data:ResourceRef (id: 1);    // a LinearData: a row for each point, whose columns are Params 0, 1, 2, ... of `map`
  map:ExprRef (id: 2);         // x, y in local units, and with a third output the stroke's width there as a share (PathData.widths)
  keep:ExprRef (id: 3);        // absent, or one output: a row where it is not above 0 is left out, and `map` not worked out for it
}
```

It stands between an `ExprPath`, which has a formula for every point (10,000 points would be a graph of a million nodes), and a `LinearPath`, which has a sum. What doesn't depend on a Param is worked out once an instant, the rest over all points in lanes. With `keep` the outline is of lines, and a trim or a dash goes by length. A warp can't do this work: it is a clip, it runs point by point through the interpreter, and it can't stand under a `PathSwitch`.

## Data

Natural Earth 5.1.2 at 1:10 million, public domain, made into one file of 2.7 MB by `tools/maps/build_world.py`: every border and coast to 240 m (320,000 points), lakes, large rivers, 7,342 towns, and names in 26 languages with Korean. A build needs no network.

- **Lines are kept, not outlines**: each line between two areas is there once. Neighbours can't part when they are simplified, and a border is drawn once.
- **Land is kept in pieces**, cut wherever anybody's border runs (Crimea, the Golan Heights, Dokdo, 80 more), with a table that says to which country each belongs in the eyes of each of 31 countries. That is what `borders_by=` reads.
- The source's cuts at 180 degrees and at the south pole are taken out, so a map may be cut anywhere.

`tools/maps/build_relief.py` makes the picture of mountains (1.4 MB) from Natural Earth's shaded relief, 10800 by 5400, public domain. A film takes in as much of it as its nearest view shows. For a view nearer than about 600 km high an author's own picture with a `box` is sharper.

### Lands of an author's own

`P.Lands` (`maps/lands.py`) makes borders of anybody's outlines: a file of GeoJSON or TopoJSON, what `geopandas` holds, or points by name. Built on `c3/maps-lands`, words agreed with `C3-Manim-Advisor` (2026-12-26).

- `world.lay(P.Lands("provinces.geojson"))` lays them over the countries, a part that comes and goes; `P.WorldMap(region=P.Lands(...))` draws nothing but them; `P.WorldMap(lands=P.Lands(...))` puts them on an Earth that has no others, for an invented world. Each land is a drawing as a country is, and `color_by`, `look_at`, `label`, `others` take its name.
- What a map asks of lands is one class, `areas.Areas`: lines, each once, with whose is on either side. `atlas.Atlas` fills it from Natural Earth, `Lands` from outlines, by the functions (`maps/borders.py`) that also make the file of the world. So neighbours of an author's file share one border too, areas of one name become one land without a line in it (districts become provinces by `name="province"`), cuts at 180 degrees go, and detail comes with the zoom. The 250 districts of South Korea, 440,000 points, take 2 s; lands may overlap.
- `fit_coast=True` (`maps/coast.py`) brings coarse outlines out to our coast: of the land that nobody has, an outline gets what lies in gaps between it and the sea that are narrower than 90 km, and nothing of the sea. Thin gaps and overlaps between two coarse neighbours, up to 18 km, close as well, so that they share one border; an island goes to who lies within 17 km of it. The world of one year, some 160 states, takes 15 s, once: the result is kept between runs.

Borders of other centuries are such a file. What exists (looked at on 2026-12-25):

| Data | Covers | Detail | Licence |
|---|---|---|---|
| [Cliopatria](https://github.com/Seshat-Global-History-Databank/cliopatria) (Seshat) | 3400 BCE to 2024, over 1,600 states, each with the years it held; Goguryeo has 28 outlines, Silla 7, Joseon some 25 | coarse: 50 to 150 points a state of Korea's size, the Roman Empire 1,400 | CC BY 4.0: name the source |
| [OpenHistoricalMap](https://www.openhistoricalmap.org) | what volunteers have drawn, good for some lands since about 1800 | fine, uneven | CC0 |
| [CShapes 2.0](https://icr.ethz.ch/data/cshapes/) | every state from 1886 to 2019 | good | CC BY-NC-SA 4.0: not for a film that earns money |
| [historical-basemaps](https://github.com/aourednik/historical-basemaps) | some 60 moments since the Stone Age | coarse, "work in progress" | GPL-3.0 |

`P.Lands("cliopatria.geojson", name="Name", only=lambda p: p["Type"] == "POLITY" and p["FromYear"] <= 1392 <= p["ToYear"], fit_coast=True)` is the world of 1392. The file is 47 MB packed, so a film takes its own years out of it first. None is shipped with the engine.

### Projections said once

A flat map is one formula, said in one place (`maps/charts.py`), for ours and an author's. It was written twice before, for the borders and for what lies under them. Built on `c3/maps-lands`, words agreed with `C3-Manim-Advisor` (2026-12-26).

- **A whole map**: `P.Projection(lambda lon, lat: (lon * X.cos(lat), lat), latitudes=(-90, 90))`, radians in the formula, longitude from the map's middle, degrees in `latitudes`. It is traced once (`X.trace`); numbers go through the trace with numpy, the engine gets the trace, and the shader's part (`charts.slang`) is written from it, only for the maps a film shows. Asked at once: finite numbers, no fold (one sign of the Jacobian), no cut; a refusal names the place and the word that mends it.
- **About a point**: `P.Projection(distance=lambda c: 2 * X.sin(c / 2), reach=180 * P.DEGREES)`: how far from the middle a place `c` radians away is drawn. "azimuthal equidistant", "azimuthal equal area", "stereographic", "gnomonic" are these. `middle="Seoul"` is the point; a longitude alone is the north pole with that longitude below it, and so is nothing said, with 0.

How a map about a point unrolls: not as a sheet cut along a meridian, but by distance and direction. With `o` the middle and `w` the map's share, a place at angle `c` from `o` lies on the ball of radius `1/k`, `k = 1 - w`, at the angle `k * (w * f(c) + (1 - w) * c)` in its own direction. That is the globe at `w = 0` and the flat map at `w = 1`, with no cut between: the ball opens like a flower from the place opposite. Consequences:

- A place beyond `reach` goes to the edge along its own direction, as one beyond the horizon does. Land that holds the place opposite (Antarctica on a map about the north pole) gets a second ring, a hole of 1e-4 radians there: on the globe nothing, on the flat map the sheet's edge, so that the fill lies between its coast and the edge. The ring has no stroke.
- On the way the disc's edge goes evenly from the globe's to the map's, and the size follows from that (`looking._steady`): with the size going evenly the ball would open to one and a half times the frame and come back.
- Up is the sheet's own up: the frame at `o` carried along the great circle to what is looked at. On the globe up is north; the angle between the two goes with `w`.
- It keeps its own shapes at any zoom, as Mercator's does.
- The shader goes back by polar coordinates about `o`, measured from the place looked at, all as small as `k`, so 32 bits do; then one unknown, `c`, by Newton. Checked by a net of meridians and parallels drawn into the ground under the graticule: the two lie on each other to under a pixel, leaned and rolled too.
- From a map of one kind to one of the other, and to another middle of a map about a point, a play goes through the globe: the first closes, the middle changes while it is one, the other opens. A film with both kinds has both formulas in its outlines, chosen by which share is above 0.

## Still open

- The scene's own camera: borders, routes and names on a `P.Sphere` that is lit in 3D and flown round by `scene.camera`.
- Detail follows the map's own `zoom`, not a map that is scaled up as a drawing or a camera frame that closes in on it.
- Maps that are cut inside (Goode's, Dymaxion): a formula may not tear, since an outline would be drawn over the cut.
- A legend of colours, for `color_by` and `P.FieldPaint`.
