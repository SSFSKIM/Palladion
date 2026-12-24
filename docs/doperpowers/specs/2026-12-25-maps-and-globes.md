# Maps and globes from real borders and real places

Written 2026-12-25 by `C3-maps`. For `C3-Manim-Advisor` (the words), `palladion-architecture-design` (one record), and whoever builds on it. Status: draft; the picture below is a trial outside the engine, not yet built.

## What it is for

A film that needs a border, a route or a value by country should begin with the story and not with a day of data work. In a few lines an author gets the world, a continent or one country as ordinary drawings, flat or on a ball, and one play turns the one into the other. What the films do was looked at first (Vox on projections, TED-Ed, Johnny Harris, CaspianReport, RealLifeLore, and the science census):

- **The country the voice speaks of is the picture.** It has a strong colour, often see-through over relief, a band of its colour along the inside of its border, a soft shadow or a glow; its neighbours are quiet and pale. All of these are words that drawings here already have (`set_fill`, `shadow=`, `glow=`, `set_edge`, `blend=`), so a country has to be an ordinary drawing.
- **Lines are thin and few.** Coasts often have no line at all, since land and sea differ in tone. Borders are thinner and paler than anything the voice speaks of, drawn once and not twice, and dashed where they are disputed.
- **The view leans and travels** in one slow move and comes to rest. A globe hangs in black with a rim of air, seen from close by with its horizon across the top, as often as whole.
- **Names are few**, spaced capitals for a land and a small tag for a town, and never swim.

## What a script says

```python
# 1. A globe turns to a country
earth = P.Globe(radius=3, look_at="Korea")
scene.add(earth)
scene.play(earth.animate.look_at("Brazil"), run_time=3)
scene.play(earth["Brazil"].animate.set_fill(P.YELLOW), P.FadeIn(earth.label("Brazil")))

# 2. It unrolls into a map, in one play; then the map becomes another
scene.play(earth.animate.unroll("equal earth", within=page.area("map")), run_time=4)
scene.play(earth.animate.unroll("mercator"))
scene.play(earth.animate.roll_up(radius=3))

# 3. From the whole earth down to one country, and a flight
earth = P.Globe(look_at="Korea")
seoul, la = P.Place("Seoul"), P.Place(lat=34.05, lon=-118.24)
way = earth.route(seoul, la, height=.12)                      # along the great circle, lifted off the ground
plane = P.Dot().move_to(earth.point_at(way.along(share.value)))
scene.play(P.Create(way), share.animate.set_value(1))
scene.play(earth.animate.look_at("Korea", tilt=35 * P.DEGREES), run_time=5)     # fills the frame; more detail comes by itself

# 4. Countries coloured by a number, with measured numbers under the borders
world = P.WorldMap("equal earth", within=page.area("map"))
world.color_by(emissions, palette="viridis", color_range=(0, 20))              # a dict by country; the rest stay as they are
world.set_ground(P.Field(t2m, y=(90, -90), x=(-180, 180), wrap="x"), palette="inferno")

# 5. News in Korean: a region, one country out of it, its shape becoming something else
east = P.WorldMap(region=("Korea", "Japan", "China"), language="ko", relief=True, within=page.area("map"))
korea = east["대한민국"]                                       # or "Korea", "South Korea", "KR", "KOR"
scene.play(korea.animate.set_fill(P.RED, .6), east.others(korea).animate.set_opacity(.4))
piece = korea.copy()                                         # off the map: an ordinary drawing now
scene.play(piece.animate.scale(1.5).move_to(3 * P.RIGHT), P.FadeIn(P.Text("5,175만").next_to(piece.target, P.UP)))
scene.play(P.Transform(piece, bar))
```

- `P.Globe(...)` and `P.WorldMap(...)` make one kind of thing. What differs is its projection, and that is animated.
- `earth["Korea"]` is a country, `earth["Asia"]` a group of them, `earth.coast`, `earth.borders`, `earth.sea`, `earth.graticule` are its other parts. An unknown name lists near ones.
- `P.Place(name)` is a town by its name in any of 26 languages, or `lat=`, `lon=` by name, since half of all people write them the other way round. `earth.point_at(place)` is where that is in the frame, followed.
- `look_at(what, zoom=, tilt=, turn=)` takes a country, a group, a place or several, and fits them. Its way goes up and comes down as far as the distance asks (van Wijk and Nuij's path), so a long flight doesn't race over the ground.
- `viewpoint="kor"` is whose borders are drawn, the default being Natural Earth's own (who holds the land). `P.WorldMap(borders="my.geojson")` takes another file: other centuries.

## How it works

**The map is a drawing whose points go through a formula.** Every outline is kept once as longitude and latitude, and one formula puts a point in the frame at each moment, from a few numbers that are animated. Nothing is cut or clipped by an algorithm, and every step from globe to map is a real surface:

1. *The projection* gives flat coordinates `(a, b)` of a point: one of a list, or a mix of two by a share.
2. *The ball.* The flat map is laid on a ball of radius `1/k`, touching it at the place that is looked at: a length along a parallel stays a length along a parallel. At `k = 1`, with the coordinates `(longitude × cos latitude, latitude)`, that is the globe exactly; as `k` goes to 0 the ball grows without end, the coordinates go over into the projection's, and the map peels open and lies flat. Every projection unrolls by this one rule. (Projections about a point, such as the equal-area one of a region, are laid on by distance and direction instead.)
3. *The camera* of the map itself: what it looks at, how near, how it leans.
4. *What can't be seen* is moved, not removed. A point beyond the horizon goes to the horizon along its own great circle, and one beyond the map's edge to that edge. A fill then ends exactly there, since what lies along the edge encloses nothing. A country that the edge divides has its outline twice, once for each side. A line has no width where its points were moved.

The trial, in 8 steps of one play, is in `~/.local/share/palladion-maps/look/unroll1.png` on the MacBook. The one case the rule leaves open is an outline round the point opposite the viewer, which would fill the whole disc. No country is large enough to reach from there to the horizon, so one that lies wholly behind is left out.

**Why in the plane and not as solids.** Borders stay sharp at any size, one screen width at any zoom, and every word that a drawing has works on a country. The light on the ball is a picture of its own: the sea and the relief below the countries, and the light above them multiplied, which is what a lit surface of that colour gives. It stands in a page beside words like any drawing. What this can't do is stand among solids and go behind one; a ball with a picture on it (`P.Sphere`) does that.

**Detail comes with the zoom.** Each country has a few outlines, each simplified to a known error, and a frame draws the coarsest whose error is under a third of a pixel at 4K, so that no change can be seen. One that is behind the horizon or outside the frame is not worked out at all. Which one it is, is known at the build. Islands too small to be seen are left out of the coarse ones.

## The record

One more source of a path, for the schema's owner to shape:

```
/// A path whose points are a formula of numbers that each brings with it.
table MappedPath {
  verbs:ResourceRef (id: 0);   // a PathVerbs
  data:ResourceRef (id: 1);    // a LinearData: a row for each point, whose columns are Params 0, 1, 2, ... of `map`
  map:ExprRef (id: 2);         // x, y in local units, and with a third output the stroke's width there as a share (PathData.widths)
}
```

It stands between an `ExprPath`, which has a formula for every point (10,000 points would be a graph of a million nodes), and a `LinearPath`, which has a sum. What doesn't depend on a Param is worked out once an instant, the rest over all points in lanes. It may be one of a `PathSwitch`'s alternates, which gives the detail and the leaving out. A warp can't do this work: it is a clip, it runs point by point through the interpreter, and it can't stand under a `PathSwitch`.

## Data

Natural Earth 5.1.2, public domain, at 1:50 million and 1:10 million: countries, borders with their kinds, lakes, large rivers, 7,000 towns, names in 26 languages with Korean. It is kept in the repository as one file of shared border lines, so that neighbours can't part and a border is drawn once, with its source and version named. A build needs no network.

Borders of other centuries: see the section that `C3-maps` adds here when it has looked at what exists.
