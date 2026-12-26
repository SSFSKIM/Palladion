**Shot (42.2 s, 60 fps, 16:9, silent; 0 lint findings):**
- **0.0–7.5 s:** Front-3/4 reveal of an assembled 50mm f/1.4 prime lens on an optical bench; the 9-blade iris breathes once behind coated glass.
- **7.5–14.0 s:** Upper-front cutaway lifts and dissolves, exposing 6 Double-Gauss lenses, brass cam/bayonet, iris, and full-frame CMOS sensor.
- **14.0–24.2 s:** Front glass slides forward; close-up on the rotating knurled ring, pivot/cam pins, and 9 shingled blades sweeping `f/1.4→f/16→f/1.4` with a top-left f-stop scale, then elements re-seat.
- **24.2–36.2 s:** Gold (in-focus) and cyan (near, out-of-focus) sources refract 3D cones and rays onto the CMOS wafer; stopping down `f/1.4→f/16` blocks outer rays at the blades, narrows flux, and shrinks the cyan Circle of Confusion to a sharp dot, then reopens.
- **36.2–42.2 s:** Rays fade, cutaway locks shut, camera settles on a closing silhouette.

**Workarounds & guide:** A `ShaderMaterial` field named `base` raised `ValueError: ShaderMaterial: 'base' is a name every object has, so give that field in values={'base': ...}, and read it as value('base')` (renamed `albedo`). Since `ShaderMaterial` is opaque, the fading cutaway and glass use PBR with matched normals. The guide omits `ShaderMaterial` attribute collisions and that `Mesh` lacks `emission=` (used `.node.emission`).
