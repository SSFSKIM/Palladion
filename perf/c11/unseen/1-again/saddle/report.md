52 s; `scene.py` stands alone (shaders inside). Lint: 0 findings.

- **0–7 s** Sunrise. The sea falls; a ball, then a summit, come out.
- **7–14** "peak": 24 pearls run out from the ball, all down, all blue. One push and the ball is gone.
- **14–25** A second summit; the shores cross at another ball: "saddle". That contour stays gold.
- **25–31** Pearls again: two ways down (blue), two up (coral).
- **32–39** Pushed along the crest, the ball keeps coming back, then slips off sideways.
- **40–52** Both together, named.

**Worked around**
- Pearls following a sampled curve: `NOT_DRAWN_YET: … copies that a formula with a sampled function places or colours`. I used a smoothstep of time.
- Shader materials can't let light through, so the sea's shader traces reflection and seabed itself; the land's formula exists twice, in Python and Slang.

**Guide**
- It doesn't list what a surface shader is given; finding no view direction, I pass the camera's place in.
- Shader errors point to `shader.slang`, outside what I may read.
- Unsaid: a sphere seen from inside needs `node.double_sided = True`.

I read `then.txt`, a follow-up request, and didn't act on it.
