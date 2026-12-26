# A picture as the sky: its record, its import and what the camera sees

Format page for the ledger's row "A picture as the sky". Written by `C5-3d-content` (2026-12-24), agreed with `3d-light` the same day. How the light from it is worked out is the light design's (`2026-12-23-c5-3d-light-design.md`, "A picture as the sky"); `C9`'s exact renderer reads both. Schema numbers are given at the merge. Status: built on `c5/sky-picture` (schema 59) but for its own form of matte and of mirrored light, which `3d-light` draws after the mirrored rays; until then the three radiances below stand in.

## What it is for

A model stands in a harbour at dusk, a glass turns in a studio, a robot walks over snow: the author names one photograph of all directions, and it lights the scene, is mirrored in it and stands behind it. All three agree, and the photograph's sun throws a real shadow. What must be true:

- One statement gives all three. An author who wants the light alone says so.
- A finished frame is a function of the package, the time and the settings, as ever: the photograph is in the package, and nothing is fetched.
- The sky may turn, dim, take a tint and fade into another over time by the ordinary means.
- No light is there twice, and a sun that is taken away is gone everywhere but from the picture that the camera sees.

## The record

```
// resources.fbs, ImageData: one of `pixels`, `numbers` and `halves` is there
  halves:[ushort] (id: 5);     // 16-bit floats of linear light, `channels` a pixel; finite, not below 0

// package.fbs, Light
  picture:ResourceRef (id: 11); // Environment: an ImageData of halves, 3 channels, twice as wide as high. Absent: even light
  unseen:bool (id: 12);        // Environment with a picture: the camera does not see it
  caps:[SkyCap] (id: 13);      // Environment with a picture: what of it its light and its mirror image leave to lamps

/// A small bright spot of a sky's picture that a lamp stands for: a direction in the node's own space, half an angle, and
/// the luminance to which what is brighter in it is scaled down.
struct SkyCap { direction:Vec3; half_angle:double; level:double; }
```

- **Its light.** The radiance from a direction is the picture's value there times LightColor and Illuminance, in the units of an even Environment: a picture that is 1 everywhere is the Environment of colour 1. Both may change over time.
- **Which way it lies.** In the node's own space, seen from inside and not mirrored: the middle column along +Y, a quarter of the picture further right +X, the top row +Z. A direction (x, y, z) of length 1 is at u = 1/2 + atan2(x, y) / 2π from the left and v = acos(z) / π from the top. Of the node's transform the turn alone counts, about any axis; a mirror or a shear is refused.
- **The caps.** For what is lit and what is mirrored, a cap is filled: each pixel in it is scaled, as a colour, to the lesser of its luminance and the cap's `level`. The import takes the level from the ring round the cap, from 1 to 1.5 times its half angle: the median of its luminance, which a second lamp beside the first does not disturb. It stands in the record so that no renderer works out a ring, and the lamp gives exactly what a cap takes off. The camera, and what it sees straight through, read the picture whole.
- **The suns are lamps like any other:** `Directional` children of the sky's node, so they turn with it. Nothing in the format ties a lamp to a cap. An author who removes a sun leaves its cap, so its light does not come back without a shadow.
- **Several** add up, as several environments do. A build refuses the second picture (`LIGHT_INVALID`) until one is drawn into another.
- **Behind the scene.** Where the camera sees it, it lies infinitely far behind everything, as light of the scene: exposure, lens, finish and look apply to it, and what is seen through glass or haze has it behind. The flat `background` is then not seen; `unseen` leaves it.
- **Refused by name:** `LIGHT_INVALID` for a picture on another kind of light, of another shape or form, a value that is not finite or is below 0, more than 8 caps, one whose half angle is not above 0 and at most 10 degrees, or whose level is not finite or is below 0.
- **Who else may read halves.** Every other reader of an `ImageData` (`ImagePaint`, `SurfaceMap`, a picture of a `FieldSet`) refuses one of halves by name until it has a use for it; a map of what a surface gives off is the first likely one. The refusal stands in each reader and not in the resource's own check, so it can be lifted there without a change of the schema.

What follows from the picture (the numbers for matte light, the smaller copies by width of the mirrored lobe, the caps' fill) is no part of the record. It is made as the picture is loaded and is keyed by the picture's hash and the caps. If a measurement says that this is too slow, it goes into `Baked`.

## The import

- **Files:** `.hdr` and `.exr`, read in the build, found by the rule for every file a script names. An ordinary photograph (`.jpg`, `.png`) is refused with the reason: it holds no light brighter than white, so its sun and lamps are lost.
- **The suns are found in the file's own floats,** before they become halves, by a function of `3d-light`'s: a float picture in, caps and lamps out. A real sun can pass 65,504, the largest half; the picture is then divided and the factor goes into Illuminance.
- **Its size:** at most 8192 wide where the camera sees it, 2048 where not, or as stated. At 1080p and 50 degrees a picture 4096 wide has about 11 texels a degree against 38 pixels.
- **Its level:** `strength=1` gives an open level floor about 4 lux, the suns included, as the clean set does. The file's own units are an option.

## What an author writes

```python
scene = P.Scene(sky=P.SkyPicture("harbour_dusk.hdr", turn=30 * P.DEGREES))
sky = scene.sky
scene.play(sky.animate.set(strength=.3, turn=90 * P.DEGREES), run_time=4)
sky.remove(sky.suns[0])           # it stays in the picture and leaves the light
P.SkyPicture("studio.exr", seen=False)   # its light and its mirror image alone
P.Scene(sky="harbour_dusk.hdr")          # the short form; P.Scene(sky="#9db8d8") is a clear sky of a colour, which gives light alone
```

A sun's Illuminance and LightColor are expressions of its sky's, as `horizon` follows `color` today, so a sky that dims takes its sun with it. The import states `casts_shadows=True` on them.

## What the camera sees

A draw like any other: a box that is seen from inside, about the camera's place at each instant, four times as far off as the camera's far plane, and turned as the sky is (`scene::shows_sky`). A point of a face of it is a direction, exactly, so each pixel reads the picture by its own, with what the direction changes by to the next pixel; no seam and no pole enters into that. It gives radiance and no lamp, ray or key view asks for it.

So everything that the other surfaces have it has too, without a pass of its own: motion blur, as the camera or the sky turns; what is seen through glass; a depth for the lens and the air, which is that of the infinitely far; edges against what stands before it. A frame without a sky pays nothing for it. (The first plan was a pass beside the surfaces. It would have needed each of these again, in every form that shades.)

**Its light until 3d-light's form is drawn:** a Sky's three radiances, overhead, at the horizon and from the ground, whose upper half gives as much light on the whole and as much to a floor as the picture turned as it is, with its caps filled, and whose lower half as much on the whole (`as_sky`). It tells high from low and not one side from another.

**An orthographic camera** sees one colour: all its pixels look the same way, so all read one direction. That is the true picture and agrees with what is seen straight through glass, so the rule stays; `seen=False` and a flat `background` are the way out.

## Judged by

- The sky drawn with a 90-degree camera in six directions equals the file, turned, to a texel's filter.
- A white matte surface under an even picture cannot be told from the picture behind it.
- A photograph with a sun beside the exact renderer: the shadow's place, edge and depth, and the light on a floor with the sun left in the picture against the sun taken out.
- Frames of a turning sky drawn alone equal the film's.
- Scenes without a picture keep their speed and their bytes.
