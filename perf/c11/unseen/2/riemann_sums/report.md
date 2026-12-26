**The shot** (`~/.local/share/palladion-unseen-2/riemann_sums/scene.py`, 54 s): why a left Riemann sum converges.
- 0–6 s: a curve; what is its area?
- 6–18 s: four strips, heights from left edges; sum 10.
- 18–31 s: the missed slivers slide level into one column, Δx wide, f(4)−f(0) tall.
- 31–39 s: strips halve; half the missed area flies back as rectangles; sum 11.
- 39–48 s: 16, 32, 64 strips; the column closes; sum 12.
- 48–54 s: the limit, written as the integral.

`--strict` lint is clean. I judged stills and strips, not video.

**Worked around**
- Paper shader with a moving camera: "ShaderEffect 'Sheet' is not a part of View". I multiplied an image instead.
- Camera width from a tracker: "follows a value that changes, which a frame's size cannot".
- `LaggedStart` of `Sequential`s: "plays animations, not Sequential". I used cue offsets.
- One axis alone: "NumberLine is a member of Axes, which is not added with it". I drew a line.

**The guide** never says that effects and camera moves clash, or that animation groups refuse `Sequential` and `run_time=(a, b)`. `{{…}}` parts weren't numbered as I expected; separate strings worked.
