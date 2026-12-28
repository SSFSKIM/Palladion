# Whole 2D videos into memory (on demand only)

How fast does the frame loop deliver a whole 2D video as raw RGBA8, and what limits it? This is
not the speed of a finished file: Python, start-up and the encoder are outside it, and
`movie.py` below measures those.

The shots are C11's, whole: `linearity_native` (maths with long holds), `recap_native`
(mostly text), `projectile_native` (busy) and `illustration`. One shutter step, as in
every shipped preset. No daemon and no frame cache during a render.

```sh
cmake --build --preset release --target pld-source-2d palladion palladiond pld-ir \
  ${PALLADION_BUILD_LOAD:+-- -l "$PALLADION_BUILD_LOAD"}
# Correctness alone, on a native GPU:
python3 -u cpp/render/source/tests/video.py build/video-check --verify-only
# A booked, otherwise idle native host, at 1080p and 4K:
tools/measure --quiet-gpu python3 -u cpp/render/source/tests/video.py build/video
```

Without a GPU, `--cpu` with a small `--size` checks the program on lavapipe.
Its rates mean nothing, but its own threads' CPU time (not `gpu layer`, where lavapipe
draws) says what the loop costs on that machine. The output directory must not exist. `--frames N` cuts every shot short and marks the
report `"whole": false`; use it to check the program, not to quote a rate.

## Rows

- **`core-POOLxWINDOW`** is the scene, the loop and the 2D nodes, with that many pool
  threads and frames in flight (`--settings`, as in [rate.md](rate.md)). Here it is asked
  for every frame. A held frame's overlay is still in the product store, so it is
  composited and written out again but not prepared or drawn. `drawn` is therefore every
  frame, and `overlay_builds` in the validated run says how many were prepared. The warm-up
  leaves nothing behind: its products carry other keys.
- **`runs-POOLxWINDOW`** is what the daemon runs: a frame with the key of the
  one before it is not drawn, composited or written out, and the earlier picture is delivered
  again (`--runs`). The program
  makes the keys before any clock starts, as the daemon has them from its chunk plan. Results from
  before 2026-12-23 joined only what the scene can prove: linearity then drew 1,446 frames, not 1,266.
- **`coverage-POOLxWINDOW`** and **`coverage-runs-POOLxWINDOW`** are `core` and `runs` with
  N5's 2D function in place of `tier0`'s: the overlay node's group `coverage2d`, whose frames say
  who draws the coverage (`LightSteps` in `cpp/render/coverage2d`'s `frame_data.h`): the GPU
  here, as `front` does. Results from before 2026-12-23 had the frames of fewer than 12,000
  path points drawn on the CPU. `--functions tier0 coverage2d` runs both
  functions with the same settings; without the option only `tier0` runs.
- **`front-POOLxWINDOW`** and **`front-runs-POOLxWINDOW`** (`--functions coverage2d.front`) are
  N5's with the coverage drawn on the GPU wherever it can be, on a Mac too, where `coverage2d` leaves a frame's own step to
  the CPU.
- **`records-POOLxWINDOW`** and **`records-runs-POOLxWINDOW`** (`--functions coverage2d.records`)
  are N5's with the coverage always drawn on the CPU. The three give the same pixels.

- **`draw`** and **`reuse`** (`--old`, which needs `pld-source-legacy`) are the time of the renderer that the
  loop replaces: every frame drawn, and a frame equal to the one before it copied out again. Use them only
  where a default moves to the loop (a Mac, pictures). Compare `runs` with `reuse`, which draws the
  same number of frames. Nothing compares their pictures with the loop's.

All deliver every frame's bytes into memory the CPU reads. A timed run reads 512 words of
each there and copies only the last 16, because copying them all takes one thread 1.6 ms a
frame at 1080p on the L4, which no renderer could pass at 600 frames a second. `--copy` does
copy them all, as a consumer that keeps the frames must. `drawn` and
`delivered` are always reported apart, because a video of long holds otherwise measures the
rule and not the renderer.

`by_kind` splits the time between deliveries by the frame that ended each interval:
`new`, `held` (equal to the frame before) or `repeat` (equal to an older frame, and
drawn again). Frames overlap in the pipeline, so this shows where the
stream advanced slowly. It is not what one frame would cost alone. The wait for the
first frame is start-up and is in no kind.

## What makes a sample valid

A validated run of each row comes first. The rows of one 2D function must match each other's
bytes, whatever their settings, and a `runs` row must draw exactly as many frames as the
package's frame keys have runs. `draw` and `reuse` must give the same bytes as each other.
A timed run keeps only the last 16 frames, since a whole video would take up to 100 GB at
4K. It must match its own row's validated run in those frames, in 512 words sampled from
every frame, and in its draw count. Damage that misses both the samples and the last 16
frames would pass a timed run, but not the validated one.

Whether the pictures are right is not asked here: the exact renderer
([tests/reference/paint](../../../../tests/reference/paint)) and N5's own checks ask that.

## Reading the numbers

- Each shot is first warmed up on its own first six frames, in the same process.
- Driver allocations and frees are counted after that, over the whole process, by a
  definition of the two Vulkan calls that stands in front of the loader's (Linux only).
- Medians come with their range over six blocks. The leading shot rotates and the row
  order is balanced.
- `cpu_by_thread` is in every run, timed ones included: the busiest thread's CPU time per
  delivered frame, with the copy into the program's memory taken out and given beside it
  ([rate.md](rate.md#which-thread)). Under 0.33 ms is what 3,000 frames a second needs.
- GPU time comes from a separate profile run. That of `draw` and `reuse` also has the split between
  drawing and copying, and `threads` by name: `ran` is on a CPU, `queued` is ready but waiting for one, and the
  rest is blocked. A thread that ended during the run is in `unlisted_cpu`. Only the first 32 copies of
  each still stretch are timed, and the rest are counted at the timed copies' mean; `copies_timed` says how
  many were. The device keeps timestamps for 256 submissions, so timing every copy of a long stretch
  would push out those of the frames drawn behind it.
- `loop_cpu_by_kind`, from the profile, is what a new, a held and a repeated frame cost the
  scheduler, the pool and the stream's thread (without the copy): their clocks, read at every delivery and
  split like `by_kind`. The frames in flight blur each change of kind by a window, so read it
  from a small window or a video of long holds. `loop_cpu_by_quarter` is the same over each
  quarter of the video, where a cost that grows with the job's length shows.
- `nodes` (left out by `--no-passes`) is one more run of the first row, and of N5's first, with the graph's own
  timestamps around its nodes: GPU ms for a new, a held and a repeated frame (medians) and over every delivered
  frame (mean). `rules, new` is what the graph's rules estimate for the node in a new frame
  ([rate.md](rate.md#which-node)). It runs in program order, so its nodes add up to more than a production frame.
  A node that publishes its product, the overlay here, is `published product`.
- `pressure` is [rate.md](rate.md)'s reading, and withholds an answer if profiling changed
  the rate by more than 5%.

# Which executor on a Mac

`steps.py` draws whole frames by both of N5's executors in turns, the front passes (`coverage2d.front`) and the CPU's
records (`coverage2d.records`), and writes what a rule that chooses between them could go by. One command, on a Mac with
nothing beside it:

```sh
tools/gate run n5-mac-steps --host mac    # on the mini, through its queue
tools/measure python3 -u cpp/render/source/tests/steps.py build/steps --minutes 38
python3 -u cpp/render/source/tests/steps.py build/steps --films recap_native painted --frames 60    # a check
```

It builds the packages itself, unless `--packages DIR` holds them. It begins nothing that would end after its minutes, and
writes `steps.json` (everything) and `steps.txt` (the tables) again after every film; `left_out` names what had no time.
Its programs share the pipelines that they make (`PLD_PIPELINE_CACHE`), as a daemon's jobs do, so only the first ones compile;
`--pipelines DIR` finds what `pld-source-warm` left there (by `PLD_OVERLAY`, once for each executor).
The tables have the slowest lap in brackets behind each middle. The commit stands at the top, with how the machine was kept
awake (`caffeinate`, by the script itself). `load` and `heat` stand beside each film: the load average, and macOS's own thermal
pressure (0 nominal, 1 moderate, 2 heavy, 3 trapping), the most that was read after its runs in flight. It tells no
temperature or clocks without more rights.

- **In flight** (`fps`, `cpu ms`, `2D gpu ms`): `pld-source-2d` with the daemon's threads and window, held frames drawn once, each
  executor twice in the order A B B A. A film whose frames are heavy is cut to those that take about five seconds, the same
  for both; `first` and `count` name them (`PLD_FIRST` gives the program its first frame). `nodes` has the GPU time of each
  node by frame, from a run of its own; the 2D node goes by the name of its first pass, `engine.overlay2d...`, or, where its
  product is published, `published product`.
- **Alone** (`alone ms`, `first`): `pld-source-steps`, one picture from its description to its bytes on the CPU, as an edit and after
  50 ms of rest, with nothing that keeps the GPU's clocks up meanwhile. `first` is a frame whose outlines and paths the stores
  have not met; the others find them there, as an author's next picture does.
- **Finished files** (`file fps`): the loop's own encoder, VideoToolbox on a Mac, with the session open before the clock, each
  executor twice.
- **The pictures:** where all paints are plain colours the two must give the same bytes; elsewhere they may differ by one code of
  255. All frames of the films' node runs are compared by their digests, and those that differ again by pixels. The
  command ends with 1 where a picture is further off, or where something failed.
- **By frame:** the draws, points and tiles, what the front passes and the composite are priced at on a Mac (`front_cost.cpp`,
  `node_cost.cpp`: every dispatch made, so more than either takes), and one thread's CPU time for each executor, by itself and as
  the next frame of a film. `front_too_long` names a pass that would hold a Mac's GPU too long for one tile: such a frame is the
  records' whoever is asked for.

# A finished file through the daemon

`movie.py` times the same four videos from starting Python to a closed HEVC file, through
the daemon and the hardware encoder. **This is the speed of a video.** Linux only, and it
needs `nvidia-smi`. C11's own code stages, checks and splits each file.

```sh
tools/measure --quiet-gpu python3 -u cpp/render/source/tests/movie.py build/movie
```

- Every file starts cold: a new daemon, an empty cache directory and the frame cache off.
  Pipelines, fonts and start-up are inside the clock. The system's and the driver's own
  caches are not cleared.
- `master-1080p` and `master-4k` are what ships. `preview` at 1080p is there because the
  raw rows draw that preset. Compare raw with `preview`, not with `master`.
- `encode_job_fps` counts only the daemon's encode job and overstates the video's speed.
- A validated file comes first and fixes the decoded pixels, frame keys and draw count.
  Every later file must match it. Files are decoded outside the clock and then deleted.
- CPU time is read from the private daemon once each file is closed, in every run. It
  includes start-up and the build. `stages` splits the wall time.
- One extra run of each row samples `nvidia-smi` ten times a second. Its GPU and encoder
  percentages say how often an engine was busy, not how fully. Each reading looks back up
  to a second, so a short video's figure is rough, and `null` means too short to read.
  Check `profile_to_timed` first: far from 1 means the sampling changed the run.

What limits a file: a busy encoder with a raw rate well above it is the encoder. A busy
GPU is the GPU. Neither busy, with one daemon thread on a CPU for most of the wall time
(`busiest_ran_ns`, not `ran_ns`, which adds up every thread of that name), is that thread.

# A finished file from the loop alone

`encoded.py` runs `pld-source-2d` instead of the daemon: a warm process, `preview` frames, and the loop's
NVENC sink. It tries ways of taking the encoder's sessions. Linux only.

```sh
cmake --build --preset release --target pld-source-2d palladion palladiond pld-ir \
  ${PALLADION_BUILD_LOAD:+-- -l "$PALLADION_BUILD_LOAD"}
python3 -u cpp/render/source/tests/encoded.py build/encoded-check --verify-only --frames-too --size 1920x1080 --frames 120
tools/measure --quiet-gpu python3 -u cpp/render/source/tests/encoded.py build/encoded
```

- `core-POOLxWINDOW` draws and encodes a held frame once, and its later frames are
  repeat pictures that the writer makes (`media/hevc_repeats.h`). `--frames-too` adds `...-each`, which
  draws and encodes every frame.
- `--functions tier0 coverage2d` draws the overlay with `tier0`'s node (rows `core-...`), N5's
  (`coverage-...`) or both. It is `tier0` alone by default. `coverage2d.front` and `coverage2d.records`
  add N5's with one member taking every frame it can (`front-...`, `records-...`).
- `--cold` adds `...-cold`: the renderer is warm and CUDA is open, as in a daemon, but the video opens an
  encoder of its own inside the clock, while its first frames are made. `opening_*` says where that time
  went, and `opening_wait_ms` is how long the first finished frame waited for it.
- `--two` adds `...-two`: two sessions, each on a segment with half of the pictures to draw, into one file.
  Each is one encoder engine at 1080p. At 4K one session already uses both of the L4's engines.
  `--cold-two` opens both inside the clock, as `--cold` does.
- `--cells` adds `...-cells`: from 1,080 lines up the sink encodes only the cells of a picture that changed, by the hashes of
  its places, cut around what moves in each part of the film where that pays
  (`docs/doperpowers/plans/2026-12-25-c12-n4-cells.md`). `in_cells` of the `coded` pictures were made of `cells` cells, and
  `equal` ones were not encoded, since no place of them had changed. `--cold-cells` opens those sessions inside the clock too.
- `fps` runs from the first frame asked for to the closed file, and for `...-cold` from opening the
  encoder. `fps_to_file` adds the opening where it came first: read that for one video, and `fps` for a run
  of videos, over which the session stays open. `fps_with_session` also adds closing the encoder after the
  file was finished.
- A validated file of each row comes first. It must hold every picture at even times and be the stream a preview's
  file is (`STREAM` in `encoded.py`), and no decoded picture may be further than 35 dB from the first row's. Every
  timed file must equal its row's validated file byte for byte, and is then deleted.
- `submit_ms_per_frame` and `submit_cpu_ms_per_frame` are the stream's thread handing
  pictures to the encoder. `most_queued` near 16 says the encoder set the pace.
