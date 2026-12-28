# Where a frame's places are counted from, and what rays go through

Belongs to `C12`: [the 3D picture's design](../specs/2026-12-24-c12-3d-picture-design.md), "The structure for rays". Branch `c12/n4-53` (5990550d70), the first join of the 54th.

**What changed**

1. A frame's places in 32 bits are counted from a whole number of cells next to the camera, no longer from the camera itself (`eval::counted_from`, `cpp/eval/src/lens.h`). What stands keeps its numbers while the camera moves through a cell, and so does the list of things at rest that rays go through. Before, that list was built anew in every frame in which the camera moved.
2. The structures that a frame builds for itself are built side by side (`Fragment::abreast`).
3. A small posed shape seen at several moments is built at the shutter's middle one and refitted to the others.

**Every 3D frame changes by rounding,** and its keys and digests with it.

## Is the new counting further from the exact picture, or nearer?

Neither. Frames with light from all round refuse 64 steps (rays tell 8 moments apart), so the reference is another one: each frame drawn with the old counting, the new, and twelve other cell sizes, which differ in rounding alone. Each picture is held against the mean of all the others. RMS in codes; NVIDIA L4, 1920×1080, 8 steps, master.

| Film, frames | Old | New | The twelve others |
|---|---|---|---|
| `lens_aperture` 600, 601 | 1.06, 0.98 | 0.88, 0.88 | 0.88 to 1.16 |
| `container_port` 300, 301 | 0.310, 0.326 | 0.322, 0.301 | 0.292 to 0.335 |
| `before_play` 400, 401 | 0.50, 0.60 | 0.54, 0.63 | 0.49 to 0.75 |

The difference is the noise of the rays falling otherwise, most of it on polished metal. An error that all fourteen share doesn't show here. Item 3 changes no byte: `down_landscape`, `lens_aperture`, `container_port`, `before_play` and the crowd of forty were drawn both ways, three frames each.

## What it saves

L4 alone, 1920×1080, 8 steps, master, one program with either rule, in the order old, new, new, old. GPU time, the middle frame. The clocks were not held (1455 to 2040 MHz).

| Film | Old, ms | New, ms |
|---|---|---|
| forty figures | 39.3, 39.1 | 33.3, 33.1 |
| six figures | 16.3, 16.5 | 15.9, 15.7 |
| `before_play` | 23.7, 23.7 | 23.6, 23.7 |
| `saddle` | 23.0, 22.8 | 23.0, 23.0 |
| `container_port` | 20.6, 20.6 | 20.6, 20.5 |
| `lens_aperture` | 15.5, 15.4 | 15.4, 15.4 |
| `down_landscape` | 12.2, 12.2 | 12.2, 12.2 |

- **A crowd gains 15%,** all of it from item 3: the structures of its shapes take 9.6 ms in place of 15.3.
- **The other films gain nothing that a whole frame shows.** Their lists for rays get 0.04 to 0.15 ms shorter (`before_play` 0.53 to 0.37, `container_port` 0.35 to 0.29, `saddle` 0.28 to 0.23). The aim of 0.10 to 0.15 for the list isn't reached: what moves is still one list, built in each frame.
- Item 2 is in both columns, so its own gain isn't measured here.

## Small posed shapes, refitted from rest (28 December)

The one build a frame of a crowd's small shapes is gone. Every posed shape that has a shape at rest is refitted from it, and the
structures at rest are kept: one for each distinct set of meshes, however many figures wear it.

Forty figures, frames 30 to 54, 1080p, 8 steps, `master-1080p`, `palladion-l4`, in the order old, new, new, old. The clocks were
held at 1,200 MHz, because the card lowers them in the gaps between two frames and the free runs then differ by 10%. One
program, with a switch:

| Milliseconds a frame | built each frame | refitted, at rest built for tracing | refitted, at rest built quickly |
|---|---|---|---|
| structures of posed shapes | 12.5, 12.4 | 6.3, 6.3 | 3.3, 3.3 |
| passes that ask rays | 15.6, 15.6 | 15.8, 15.7 | 15.8, 15.9 |
| all others | 17.5, 17.5 | 17.8, 17.8 | 17.7, 17.4 |
| **the frame** | **45.7, 45.6** | **39.9, 39.9** | **37.0, 36.8** |

- **The last column is what stands.** A refit of a structure that was built quickly takes half the time of one built for tracing,
  and rays go through both as fast, to 1%.
- **No byte of the pictures changes:** frames 30, 42 and 54 are the same in all three ways. A frame keeps about 30 MB more.
- With the clocks free the frame takes 29 to 33 ms in place of 33, by three runs of the new and three of the old.
- Six figures gain nothing that a whole frame shows (15.6 to 15.8 ms in both, free clocks, at rest built for tracing).
