# One long video of real shots

**Inside an eleven-minute video a frame costs 10 to 15 times more CPU to
describe than the same frame in its shot alone.** The cost follows
everything the scene holds, not what is on screen. No single shot
shows it: they last 6 to 100 seconds, and C7's nine-minute test video
repeats a few simple squares.

[`film.py`](film.py) puts eleven of the library's 2D shots into one
narrated scene, one after another: 20,271 frames at 30 fps, 11.3
minutes, ten source projects. Each shot is built by its own script,
unchanged. The film counts its clock and anchors from its start and
takes everything off screen at its end. The repository's two locked
takes are spoken over and over, inside the shots. Nothing is synthesized.

**A shot looks the same in the film as alone.** 110 pictures, ten a shot,
both sides of every cut among them, are equal in every pixel (CPU
raster, 960×540).

## What a frame costs to describe

One thread of an x86-64 build host, one process at a time, the middle 200
frames of each shot, weighted by the shot's length. *Today* is the
evaluator with its frame key. *New* is the description of C12's
renderer. [Record](film-cost.json): 2026-12-22, `0d689b82f`, on C7's
branch before it landed.

| Film | Frames | Today: shots alone → film | New: shots alone → film |
|---|---:|---:|---:|
| two shots | 3,239 | 0.74 → 1.27 s (1.7×) | 0.22 → 0.45 s (2.1×) |
| four | 5,933 | 1.26 → 5.39 s (4.3×) | 0.57 → 3.11 s (5.5×) |
| the eight that never read the clock | 14,506 | 4.70 → 28.6 s (6.1×) | 1.80 → 6.55 s (3.6×) |
| all eleven | 20,271 | 7.68 → 113.7 s (14.8×) | 3.45 → 35.3 s (10.2×) |

- **A step that reads the scene's clock runs at every frame of the film,**
  though its object is off screen. The new renderer runs about 2,500
  steps a frame everywhere in the film, against 1 to 110 in eight of the
  shots alone. Three shots read the clock (`physics`, `impulse`,
  `squeeze`) and the other eight pay for them.
- **The rest grows with the number of objects:** in the film of eight a
  frame still costs 3.6 times its shot's.
- **The new renderer joins none of the film's repeats:** it draws 20,271
  frames where 12,861 would do. A clock reader anywhere counts the whole
  film as changing. Every frame it draws is right (`pld-source-runs` on
  software Vulkan at `f4602ae1d`, 320×180).

The film's build is linear: 12.4 s, as long as its shots built one by
one. But an edit anywhere repeats all of it.

## A longer hold near the start

Ten more frames at the end of the first shot move the other ten shots.
C7's chunk cuts then encode **1,186 of 20,281 frames** again, 10 of 139
chunks. Cuts every eight seconds would encode 19,081.

1,110 of the 1,186 are one shot, `physics`. It reads its values from the
scene's clock less its own start, and after the move that difference
rounds differently: 67 of its frames differ in their last bits, spread
over all its chunks. The other nine shots keep every frame, `impulse`
and `squeeze` too, which round the clock to a frame number first.

## To a finished file, and again after an edit

`sitting` runs `scene.py --encode`, as an author does: from nothing, again
unchanged, after each shot's registered edit, and an edited film from
nothing. The clock is the whole command's. Not measured yet.

`encoded` runs C12's `encoded.py` on the film: today's renderer and the
new one, first frame to closed file. Not measured yet.

## Limits

- An author would write one scene's shots with shared parts and fades
  between them. These share nothing and are cut hard.
- The library's other ten 2D shots are left out: six use forms the hard cut
  can't name yet (`gears`, `thin_film`, `linearity`, `row_swap`,
  `tetrahedron`, `camera_pixels`), two run at 60 fps, `flask` bakes its
  motion outside its scene, and `circle_area` makes its scene on import.
  Nothing in the film is 3D.
- The speech is two takes repeated, unrelated to the pictures.
- C7 tunes its chunk plan on this film (from 2026-12-22), and C12 its
  description of a frame. It isn't a held-out workload.

## Replay

```sh
tools/env cmake --build --preset release --target palladion palladiond pld-ir pld-scene pld-overlay-pdl pld-tier0
tools/env python3 -B -m perf.c11.film check
tools/env python3 -B -m perf.c11.film cost "$NEW.json"
tools/env python3 -B -m perf.c11.film hold      # also needs pld-chunk-ranges
# On a booked device:
tools/measure --quiet-gpu python3 -u -B -m perf.c11.film sitting "$NEW_DIRECTORY" --size 1920x1080
```
