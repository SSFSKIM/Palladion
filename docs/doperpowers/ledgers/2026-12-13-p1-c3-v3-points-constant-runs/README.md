# C3 V3: points read live where the geometry is constant, against the release

These runs use Manim CE 0.20.1, the pinned release, and record the values the SDK's tests compare against.
Manim is never imported by a committed test. Each test reads a copy of an output here, named beside it.

| Script | Output | Copy the test reads | Test |
|---|---|---|---|
| `reads.py` | `reads.json` | `python/palladion/mobject/tests/constant_points_reads.json` | `test_constant_points.py` |
| `follow.py` | `follow.json` | `python/palladion/mobject/tests/constant_points_follow.json` | `test_constant_points_scene.py` |

- **`reads.py`** builds seven shapes: Line, Arc, Circle, Polygon, a VMobject path, NumberLine and Arrow.
  - It carries each shape's points by five affine maps: static, shift, rotate, scale and stretch.
  - It records `get_start`, `get_end`, `get_anchors`, `points`, `points[1]`, `points[-2]`, `get_center_of_mass`,
    `point_from_proportion` at 0, 0.3, 0.77 and 1, and Polygon's `get_vertices`.
  - The test reads the same shapes through `.live`, with every world read bound to the map. That checks the SDK's
    point layout (four points per cubic) against the release's for each class. The stretch checks that
    `point_from_proportion` walks the length table under the transform.
- **`follow.py`** plays three scenes, each one animation of run time 1 under `linear`:
  - Rotate on a Line;
  - `.animate.scale` on a Circle;
  - `.animate.shift` on a NumberLine.

  At progress k/10 it records what an updater reads of the moving shape. The test builds the same scenes with
  dots following `.live` reads, evaluates the package with `pld-ir` at 10 frames a second, and compares each dot's
  centre at frames 0 to 10.

Run either script with:

    env -i HOME="$HOME" PATH=/usr/bin:/bin:/Library/TeX/texbin PYTHONHASHSEED=0 \
        ~/.local/share/palladion-spikes/s2/venv/bin/python -P -s <script>
