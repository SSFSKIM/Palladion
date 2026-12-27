**Shows:** an ordinary spiked virus, close. The camera draws back; the dark wall behind it is a giant virus (after Mimivirus, roughly to scale). Its five-armed star glows, cracks and opens like a flower, light pours over the small ones, and its thread of genes winds out.

**Would have shown, and didn't**
- Shallow focus: "Solids have no lens yet".
- Flesh that light shines through; an amoeba swallowing the giant: I found nothing in the guide for soft translucent bodies. Not tried.
- Fibres that give way to the petals: no collisions in the guide.
- A glowing tube through points that grows: `SOLID_INVALID: Curve3D.pointwise_become_partial(...) ... a round tube that is one mesh`.

**Faked or computed myself**
- Out-of-focus specks are `Halo`s.
- Light shafts: my own `ShaderVolume` (`light.slang`, needed beside `scene.py`); nothing throws a shadow into a `LightCone`, so three viruses' shadows are worked out by hand.
- The threads are a mesh given moment by moment.
- Fibres under the petals are shortened beforehand; their recoil is a formula.
- All geometry is my own.
- The giant is hidden at first by dimmed lamps; the small virus has its own. Colours and glow are invented.

**Still poor**
- Shell and petals look like moulded plastic.
- The light turns brownish at the far left.
- Specks in dark water recall stars.
- A few fibre tips still touch a petal.
- I judged motion from strips, never a playing film.
