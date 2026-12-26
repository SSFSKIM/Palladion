**Shows.** Under water, a polar bear tugs and bites a net signed "no bears, no whales". A humpback glides in; they touch noses; he looks up. Cut to sunset: she leaps the endless fence, him standing on her back. Needs `scene.py`, `bear.py`, `look.slang`.

**Wanted, and what stopped me**
- Lit, refracting spray and bubbles: "only surfaces of the engine's own material can be copied yet". Drops are plain balls.
- Copies following my motion tables: "a formula with a sampled function places or colours".
- Thick mist: 114 see-through puffs under motion blur killed the renderer (20 s watchdog). 24 remain.
- Two skies, one per shot: "a scene has one".
- Fur, a bending skinned body, water, light shafts: nothing in the guide.

**Faked or computed myself.** All light and shadow is in my shaders, not the engine's; also sculpting, hair, limb reach, swimming, drop flight, reflections (whale as rods; the bear has none).

**Still poor.** Bear's limbs look jointed, his face hardly acts; paws sink into rope and snout. Fins look stuck on. Splash is glitter more than water. Whale is dim under water.

**Not checked.** I saw stills and strips, never the film running; no full encode was made. Blurred 12-frame strips across the shot finished after the mist cut; the margin on software Vulkan is small.

**Reading beyond the brief.** I read SDK source, not only docstrings (`emission` comes from there), and a search showed a few lines of `shaders/` and a shader test.
