# From a save to a package: where the seconds go, 2026-12-23

**The question.** For heavy scripts by fresh authors (`perf/c11/unseen/1/`), 17 to 80 s pass between a save and the start
of planning, on every edit. What takes them, and what removes them?

**The answer.** Three quarters or more is the authors' own NumPy, most of it light baked into meshes. Our part was 2 to
8 s and is now 1 to 2.5 s; the packages are the same byte for byte. What is left to win is in the authors' part: lamps
that cast shadows, and results kept between runs.

**Decided 2026-12-23** (palladion-advisor, with edit-preview, C3 and palladion-e4): a package may use a result of an
earlier run where the author marks the function (`@P.cached`) and the result is found by the whole content of what it was
made from. Built for the forty-ninth: `../specs/2026-12-23-kept-results-design.md`.

**How it was read.** `python3 -m perf.c11.script_time SCRIPT`: the script runs as it always does and its main thread is
looked at every 4 ms, which adds 3 to 8%. Host `palladion-l4-spot2` (as the L4 host: Xeon at 2.2 GHz, 16 threads), one
warm daemon, no drawing. Others used the host too: the tables are from minutes when its load was under 7.

## The stages, before

The closed forty-seventh's tree (c904f6461), seconds, `scene.py --build`:

| | whole | the author's computing | objects | imports | compile | wire | build job | package |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| reading_room, from nothing | 60.3 | 53.0 | 4.7 | 0.6 | 0.3 | 0.7 | 0.8 | 175 MB |
| the same again (its author keeps his light on disk) | 21.6 | 13.7 | 4.7 | 0.5 | 0.3 | 0.7 | 1.4 | |
| container_port | 65.4 | 61.5 | 1.8 | 0.7 | 0.1 | 0.4 | 0.7 | 88 MB |
| forces | 34.7 | 32.3 | 1.3 | 0.5 | 0.1 | 0.1 | 0.2 | 24 MB |
| saddle | 20.5 | 15.0 | 2.8 | 0.5 | 0.3 | 0.5 | 1.2 | 141 MB |
| rotation, a light one | 3.2 | 0.0 | 2.3 | 0.5 | 0.2 | 0.0 | 0.0 | 1 MB |

After the author's own change, without the profiler: 49.8, 57.1, 33.4, 18.5 and 2.9 s.

- **Nothing is decoded, checked or compressed element by element in Python,** which was the first guess. Arrays go to the
  wire as they lie, and the daemon keeps equal ones once. In the build job validation takes 0.02 to 0.07 s, laying out
  and hashing the package 0.1 to 0.2, and the longest part was writing the file over the last one, up to 0.7.
- **Opening** costs a run nothing: the daemon keeps the package it built and makes its evaluator beside the reply. A new
  daemon given the file reads and verifies it in 0.01 (rotation) to 0.21 s (reading_room) and makes the evaluator in 0.02
  to 0.25.

**What the authors compute**, seconds of the same runs:

| | light and shadow, baked | what our engine will not do for them |
|---|---:|---|
| container_port | 54.8 | 8.5: the cranes, ships and containers |
| reading_room | 39.9 | 8.3: a book whose turning pages are a mesh for each frame; 9.5: the room |
| saddle | 6.5 | 4.6: a landscape worn down; 6.7: its meshes |
| forces | 0 | 28.2: a molecular simulation; 3.7: a surface round the molecules |

Lamps that cast shadows and a lit sky, now in work, remove the first column. A mesh that can bend over time would remove
the pages, and with them many of reading_room's meshes.

## What was ours, and what removed it

The forty-eighth's tree (3a21249d5) and this branch by turns on a quiet host, the scripts with their heavy functions kept
so that the author's part is short; whole command, seconds, the lower of two runs, which differ by 5% at most:

| | before | after | ours before | ours after |
|---|---:|---:|---:|---:|
| reading_room | 17.9 | **13.5** | 7.6 | **2.5** |
| saddle | 8.9 | **6.2** | 5.3 | **2.5** |
| container_port | 9.2 | **7.4** | 3.5 | **1.7** |
| forces | 2.4 | **1.7** | 2.1 | **1.4** |
| rotation (as written) | 2.3 | **1.0** | 2.3 | **1.0** |

"Ours" is everything but the author's computing, from the profile. By cause, the largest first:

1. **An author's normals were checked in NumPy**, mesh by mesh: brought to length 1, a corner without one looked for, the
   side they point to compared with the triangles'. 3.2 s for reading_room's 2,662 meshes, 1.4 saddle, 1.1
   container_port. Now one pass in the compiled writer's module: 0.12, 0.07 and 0.04 s, with the same bits; NumPy does
   it where there is no build. All of reading_room's objects take 0.6 s instead of 4.6.
2. **A `Polygram` was written to its node again for each of its groups**, so its cost grew with their square: 1.3 of
   rotation's 2.3 s for one grid of 798 dots. Its points are now made at once, in 0.02 s. Expression corners go the old
   way.
3. **Replacing the package file waited for the disk.** ext4 writes a file's data out before it is renamed over another:
   0.46 to 0.54 s for 175 MB, on every run but the first. Linux now exchanges the two files and removes the old one.
   The step is still one for a reader. A power cut within seconds can leave the new file short, as it always could the
   first time; the next run writes it again.
4. **Copies.** The wire was copied twice in Python and put together from a growing buffer in the daemon, and the package
   was cleared before it was filled. Each is now written once.
5. **Hashes.** Every resource was hashed on one thread, and again for each level of morphs. Now once a build and on
   several threads: 175 MB in 17 ms instead of 98 on an M2 Pro, 0.04 s less on the Xeon.

## What an edit costs

Every edit runs the whole script. Seconds, whole command, one run each of the shots as written, by turns:

| | the 48th's tree | this branch | this branch, results kept (prototype) |
|---|---:|---:|---:|
| reading_room | 60.8 | 58.5 | 13.5 |
| container_port | 63.2 * | 51.9 * | 7.4 |
| forces | 34.0 | 34.2 | 1.7 |
| saddle | 19.9 | 16.6 | 6.2 |
| rotation | 2.2 | 1.0 | 1.0 |

\* Another's load came and went under these two; the table above has the fair difference, 1.8 s. In forces the 0.7 s that
the branch saves are less than the simulation varies by.

The last column is an edit outside what the kept functions read. The authors' own changes were such an edit in
container_port and saddle. In forces and reading_room they changed what the simulation and the light are made from, and
most of that is computed again.

## What was looked at and left

The first two savings are estimates from the profile, not measured.

- **Normals and positions as 32-bit floats** would halve these packages. It changes the schema, and after the above it
  buys about 0.4 s of reading_room's 13.5 and nothing visible elsewhere.
- **Handing the wire over in shared memory** instead of through the socket: about 0.15 s for 175 MB, for a change to the
  protocol on both systems.
- **Imports**, 0.5 s of every run: the ready Python process of `palladion preview` saves them already.
- `accumulation`, `kirchhoff`, `vector_spaces` and `orbits` were looked at once, on a busy host: no single cause stands
  out. `hub_gear` does not run on the forty-eighth's tree, which renamed `Surface(smooth=)`.

## Not verified

- No picture was drawn; that the packages are the same bytes, on all five shots, stands for it.
- No whole shot was timed on a Mac. The changed C++ and the mesh, writer and polygram tests passed on the mini.
- The sanitizer build and the GPU tests were not run. Linux had the whole SDK suite and the daemon's, client's, build's
  and package's tests. One SDK test fails there by its order in a worker, on the base too: `test_tick_placement.py` leaves
  a `get_angle` on `NumberLine`, which `test_fix_in_frame.py[NumberLine]` then finds.
- The exchange of files on a system other than ext4. Where Linux refuses it, the rename is as before.
