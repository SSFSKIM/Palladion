# What an author lacked, drawing the clock in Palladion (one shot; shot 4 will add to it)

From C5-cinematic-3d, 2026-12-25, for C3-Manim-Advisor and C5-3d-content. Ordered by how often the clock asked for it. The scene is 212 parts on 12 moving bodies, 8 to 14 lamps and a camera whose focus moves all the time. Exact messages: `notes/engine.md`, numbered as here in brackets. Engines: main 971e68a2 and `c5/clean-set` 61d5c6cf0.

| | Asked for | How often | Now | What would have done |
|---|---|---|---|---|
| 1 | **A lamp in `P`** [3] | every lamp, 8 to 14 | `from palladion.core import Light` and `P.Mobject(lamp)`, found in an example | `P.Panel(size, power, at=, facing=)`, `P.Sun(...)`, `P.Lamp(at, radius, power, angle=)`, `P.Fill(color, lux, reach=)`; every number may follow a value (a candle flickers) |
| 2 | **Turning a thing by a value about a point** [1] | all 12 bodies: every wheel, the balance, the lever | refused, with advice about 2D paths | C5-3d-content has it on `c5/copies` (981c287429, not tried by us yet) |
| 3 | **What moves by a table** [2] | the same 12, and the camera | `X.SampledTable` with `X.sampled`: exact and fast, but no page says that this is how baked motion comes in | one paragraph in the docs under "motion from a simulation or another program" |
| 4 | **The lens** [5] | the whole shot: focal length, focus and opening all move | `fov` alone | `camera.aperture` and `camera.focus` (a distance, a point or a thing). What an author knows is "sharp from here to there", so also that form: `camera.sharp(near, far)`. My first opening, by feel, was three times too wide |
| 5 | **Exposure** [5] | the whole shot | `scene.camera.node.exposure` | `camera.exposure` in stops, and one that finds itself from a frame, printed so that it can be written down: my first picture was three stops dark |
| 6 | **The fill's reach** [2 of the faults] | the whole shot: at 1.2 m a clock in true millimetres is wrong | fixed; the clock had to be drawn a hundred times life size to get a reach of 12 mm | a word on the fill, and a default from the scene's size. Right here: a sixth of the mechanism's width |
| 7 | **More than 9 lamps with shadows** [8] | once, but it changed the picture: twelve panes became six | refused at the first frame, without naming a lamp | 3d-light is lifting it; the refusal should come at the build and name them |
| 8 | **A mesh from data that bends** [6] | once here (the hairspring, saved by being a formula). In the other shots everywhere: sails, sea, sleeves, hair, face | no way in | points by frame for one mesh (`P.Mesh(points=table)`), then skins and shape keys from glTF |
| 9 | **Opacity when a mesh is made** [4] | the 9 jewels | `.set_opacity` after | promised by C5-3d-content |
| 10 | **Placing what metal mirrors** | each of three tries at the light | nothing; found by hand with vector arithmetic | not a missing word of the engine but the largest cost of the shot: "put this lamp where that face mirrors it to the camera": `panel.mirrored_in(face, camera, distance=)` |

What needed no word that isn't there: every solid of the clock (flat outline with a rounded edge, turned profile, ribbon along a curve), images and normal pictures on them, parts within parts, the camera's path, the look.
