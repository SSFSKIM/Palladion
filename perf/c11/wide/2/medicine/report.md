**What it shows.** Inside the nose, looking from the throat towards the nostril. The swollen turbinate shuts the passage. A needle's tip glows inside it and is drawn back; the flesh shrinks behind it, slime threads stretch and snap, daylight breaks in, the needle leaves, and the first breath streams past as the camera moves in.

**Would have shown, and what stopped me**
- Real lens blur: "Solids have no lens yet". I blur the picture's sides instead.
- Light scattering in flesh: nothing in the guide.
- Sunbeams with shadows in them: "Nothing that stands in one throws a shadow into it".
- Furrow colours per vertex: `SURFACE_COLOR_INVALID: Mesh.from_samples: vertex_colors= beside the material`. I used a picture.

**Computed myself.** In numpy: anatomy, shrinking, vessels, hairs, dust, threads, the daylight in the air and what soaks through flesh. My shaders light the flesh from that, because the lamp's shadow on the wall was stair-stepped.

**Got in the way**
- `exposure=` given in `camera.set(at=..., ...)`, before `camera.set(finish="film")`, didn't take: `--measure-exposure` read 0.0. Set last, by itself, it worked.
- `normalize(at.tangentNormal(...))` failed only as "compilation ceased".

**Still poor**
- Wet highlights near the nostril burn to flat white.
- Grey-brown patches in the deepest recesses.
- The needle is small and brief, seen nearly end-on.
- The dust looks a little like snow.

I judged stills and strips, not the moving film or a master preset.
