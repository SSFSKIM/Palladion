`~/.local/share/palladion-unseen-2/1d_motion/scene.py` is final: 49 s, 60 fps, only rehearsed. `--lint --strict` is clean.

**The shot**
- 0–9 s: a duck coasts by on a fan cart. A vector's two directions fold into − (left) and + (right).
- 9–20 s: + opens into velocity, +6 m/s. Acceleration, −2 m/s², stays an outline until the fan starts.
- 20–28 s: the camera pulls back. The page below the ruler records position and velocity each second, +6 to −6.
- 29–42 s: the cart runs again. Opposite signs: slows down. Same sign: speeds up.
- 42–49 s: "− means slowing down" is struck out and becomes "− means left".

**Worked around**
- "camera.frame's width follows a value that changes, which a frame's size cannot." I animated it beside a tracker.
- A `Flex` in a `VGroup`: "Only values of type VMobject can be added". `P.Group` works.
- Arrows are polygons, so lengths can pass through zero; `P.Arrow` untried.

**Guide**
- The `.until(cue)` advice (`P.Hold()`) led me to a TIMING_CONFLICT; the stretching `run_time=(4, 40)` was what I needed.
- It doesn't say a frame's size can't follow a value.

I saw `then.txt` but didn't act on it.
