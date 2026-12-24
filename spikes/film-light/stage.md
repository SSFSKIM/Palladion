# A stage: a run of frames as plain arrays

What `pld-film-light` (`light.cpp`, `scene.slang`) lights. A folder of `meta.txt` and ten arrays without headers: little-endian, 32-bit floats (`f`) and unsigned integers (`u`), packed as listed. Writers: `stage.cpp` (a scene package), `from_blender.py` (a Blender file).

Right-handed, Z up. The unit of length is the writer's (packages: metres; `from_blender.py`: the file's own); a ray starts 2e-5 units and 6e-7 of its largest coordinate off a surface, so nothing drawn should be smaller than some ten times that. Colours are linear, Rec.709 primaries, D65.

**Time.** F frames of M moments, M at most 8. Frame f of the scene opens at f / fps; moment m is at the middle of the m-th of M equal parts of its open shutter: `(f + angle/360 · (2m+1)/(2M)) / fps`. An *instant* is `i = (f − first)·M + m`. Everything is held still within a moment: motion blur is the mean of the M pictures.

## Counts

`meta.txt`: a line each, `key value`:

| key | |
| --- | --- |
| `stage` | 1, the version |
| `first`, `frames`, `moments` | the scene's number of the first frame; F; M |
| `angle`, `fps` | the shutter's opening in degrees of 360; frames a second |
| `bodies`, `materials` | N, and N again: a frame has as many materials as bodies |
| `lamps` | L, the same at every instant |
| `look`, `aspect` | the name of the picture's look (no reader uses it: all show the engine's AgX film look); width / height |
| `body B NAME` | N lines, for people |

| file | element | count, slowest index first |
| --- | --- | --- |
| `vertices.bin` | Vertex, 32 bytes | all shapes' |
| `indices.bin` | u | 3 a triangle, all shapes' |
| `shapes.bin` | Shape, 16 bytes | |
| `bodies.bin` | Body, 16 bytes | N |
| `wears.bin` | u: the shape that a body has, or 0xffffffff where it is not there | F·M × N |
| `poses.bin` | 12 f: three rows of `[R \| t]`, `world = R p + t` | F·M × N |
| `materials.bin` | Material, 128 bytes | F × N |
| `lamps.bin` | Lamp, 80 bytes | F·M × L |
| `cameras.bin` | Camera, 80 bytes | F·M |
| `skies.bin` | Sky, 96 bytes | F·M |

## Shapes and bodies

**Vertex**: `f[3] p; u normal; u color; f[2] uv; f 0`
- `normal`: the unit shading normal n, octahedral. With s = |x|+|y|+|z|: (x/s, y/s), and for z < 0 folded to ((1−|y/s|)·sgn x, (1−|x/s|)·sgn y), sgn 0 = 1. Each number times 32767, rounded, as a signed 16 bits: x low, y high. A point with several normals is several vertices; a flat face has three of its own.
- `color`: 0xffffffff for none, else it multiplies the material's base (in all three vertices of a triangle or in none): `round(1023·√c)`, red in bits 0–9, green 10–19, blue 20–29.

**Shape**: `u first_vertex, vertices, first_index, triangles`. Indices count from the shape's first vertex, so shapes of like triangles share one list. Counterclockwise is the front.

**Body**: `u node, material, flags, 0`. One body has one material: a thing of several is several bodies. `node` is any number that names it; `material` its place in the frame's N materials (both writers: the body's own number). `flags`: 1 both sides are seen by the eye (scattered rays always meet both); 2 casts shadows; 4 unlit: its base is what the display shows, and only the eye sees it.

A thing that only moves wears one shape and gets a pose for each instant. A thing that bends wears a shape for each instant, all with the same triangles in the same order, since what joins frames follows a triangle's number. A pose that moves by less than rounding should be written the same: a body whose shape and pose are equal at all moments of a frame is traced as still, others M times. Scale and mirroring in a pose are allowed.

## Light

**Material**: 32 f by place (the flags are a `u`):

| place | |
| --- | --- |
| 0–2, 3 | base colour; metalness: f0 = 0.04 (1 − metalness) + base · metalness, matte = base (1 − metalness) |
| 4–6, 7 | emission, radiance; roughness: GGX's α = roughness² |
| 8–10, 11 | absorption inside, by unit of length: what passes is exp(−a·d); opacity, a share of rays |
| 12, 13, 14, 15 | transmission 0–1; index of refraction; flags `u`: 1 thin walled; the opacity under which a texture is cut, 0 for never |
| 16–20 | places of five images, −1 for none; no file holds images yet: always −1 |
| 21–26, 27 | where images lie on `uv`; strength of a normal image: 0 |
| 28, 29, 30–31 | coat 0–1, its roughness; 0 |

The values are those at the frame's opening (`stage.cpp`) or its first moment (`from_blender.py`).

**Lamp**: `f[3] at; f kind; f[3] x; f size; f[3] y; f flags; f[3] light; 0; f[3] way; 0`. Flags as a float's number: 1 shines from both sides, 2 casts shadows. A lamp keeps its place in the list; one that is off has `light` 0.
- Kind 0, a sun: `at` the unit vector towards it, `size` the angle it spans in radians, `light` its irradiance on what faces it (π × the radiance of a white matte surface there). `x`, `y`, `way` are 0.
- Kind 1, a rectangle: `at` its middle, `x` and `y` half its sides (at right angles), `size` its area 4·|x|·|y|, `way` the unit normal it shines along, `light` its radiance, even over the face and in all directions. By power P: P / (π · size), half of that if both sides shine. The eye never sees a lamp; scattered rays do.

**Camera**: `f[3] origin; f perspective; f[3] ahead; f near; f[3] across; f exposure; f[3] down; f aperture; f focus; f[2] shift; 0`. With (x, y) in 0…1 from the picture's top left, `o = across·(x − ½) + down·(y − ½)`:
- `perspective` 1: a ray from `origin` along `ahead + o`. `ahead` advances one unit in depth, so `across` and `down` are the picture's sides at a distance of one. 0: a ray from `origin + o` along `ahead`.
- `near`: the least depth that is seen. There is no farthest.
- `aperture` is the lens's diameter (0: a pinhole): an even round disc about `origin` in the plane of `across` and `down`; what lies at depth `focus` is sharp.
- `shift`: `stage.cpp` writes the package's here, in heights of the picture to the right and up, and the tracer ignores it. A writer with a shifted lens adds it to `ahead` (as `from_blender.py` does, with 0 here): that needs nothing of a reader.
- `exposure` multiplies all light that comes from a surface, and nothing else.

**Sky**: six `f[4]`, the fourth 0 where nothing is said: `overhead`, `horizon`, `ground` (radiance from a direction d: `ground` for d.z < 0, else from `horizon` to `overhead` by d.z), `background` (what the eye sees where it meets nothing, display-linear: neither exposed nor given the look), `fill` (the engine's automatic fill, its reach fourth) and `lean` (g·t of it); 0 for none.

## What the tracer does not read yet

Checked on 2026-12-25: `transmission`, `ior`, `absorption`, `thin`, `coat`, images, `cut`, `shift`, `fill`, a lamp's flag 2. f0 of what is not metal is 0.04 whatever `ior` says. At most 32 lamps. A picture whose sides are not as `aspect` is stretched.

## Exposure, for one who compares

`truth:` with `LINEAR=1` writes `.sum`: for each of a pixel's `PLACES` x `PLACES` parts (env, 4; each is developed by the look by itself) `(Σ light, n lit)` and `(Σ shown, n)`. The linear picture is `(Σ light + Σ shown) / n`. `from_blender.py` writes Blender's radiances, Cycles' film exposure as `exposure` and the world, so exposed, as `background`: that picture is then Blender's linear one, with no factor between them.
