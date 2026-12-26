**Final:** `scene.py`, 60 s at 60 fps. It needs `port.slang` beside it: commit both. Strict lint is clean. Motion was judged from stills and strips; I saw no video or motion blur.

**Shot:** one yellow box crosses a port at sunrise.
- 0–5 s: a crane grips it on the ship, before dawn
- 5–16: lifted as the sun rises, set on a driverless cart
- 17–28: driven between the stacks
- 28–39: a yard crane sets it in the train's last gap
- 40–50: the train leaves; from above, a gold thread draws its route
- 50–60: the whole port against the sun

**Worked around:**
- `P.Copies` with a `ShaderMaterial`: "NOT_DRAWN_YET … only surfaces of the engine's own material can be copied yet". I used separate meshes.
- Water doesn't mirror objects; my shader fakes the ship's reflection.
- 700-unit rails showed black hatching; short lengths fixed it.

**Guide:**
- Says a shader material "goes on any surface", without the Copies limit.
- Doesn't say shader fields can't be called `edge`, `fade` or `depth`.
- Doesn't say `tangentNormal` returns `SpreadNormal`, not `float3`.

I printed `then.txt` early on, so I saw the follow-up request. I didn't act on it.
