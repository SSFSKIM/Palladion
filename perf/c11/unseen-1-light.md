# What lights and shadows cost whole films

**With light from all round and every lamp's shadow on, seven of nine films (five by new authors, four of our examples) took more than twice their time on the forty-eighth landing** (1080p with motion blur, the fiftieth landing, one NVIDIA L4). At 4K two of
them, `container_port` and `reading_room`, are refused with blur, since a frame's textures and buffers together don't fit the 11.5 GB that frames may take. No later change is in these tables: what the fifty-second brings for light is still to be read.

Milliseconds a frame, with blur / without:

| 1080p | 48th | both off | lamps' shadows alone | light from all round alone | both on | 48th's speed kept, with blur |
|---|---:|---:|---:|---:|---:|---:|
| `container_port` | 6.6 / 2.6 | 5.7 / 2.9 | 21.3 / 12.7 | 32.0 / 22.1 | 39.1 / 27.9 | 17% |
| `gearbox` | 4.5 / 2.0 | 22.8 / 17.2 | 22.5 / 17.3 | 22.8 / 17.1 | 23.1 / 17.4 | 19% |
| `classroom` | 2.2 / 1.3 | 8.8 / 8.3 | 8.7 / 8.3 | 8.1 / 8.7 | 8.1 / 8.5 | 28% |
| `hub_gear` | 9.2 / 3.3 | 7.1 / 3.1 | 24.4 / 13.4 | 18.0 / 9.8 | 31.9 / 17.2 | 29% |
| `forces` | 6.3 / 1.9 | 4.9 / 2.1 | 11.9 / 5.5 | 16.1 / 8.9 | 19.8 / 10.7 | 32% |
| `diorama` | 5.6 / 2.0 | 14.8 / 11.8 | 15.0 / 11.8 | 14.8 / 11.5 | 15.0 / 11.7 | 37% |
| `reading_room` | 21.6 / 9.5 | 9.6 / 5.2 | 27.4 / 17.1 | 9.6 / 5.1 | 47.1 / 35.0 | 46% |
| `saddle` | 9.8 / 3.9 | 6.5 / 3.9 | 12.7 / 8.2 | 15.6 / 9.8 | 18.0 / 12.4 | 54% |
| `ripple` | 3.4 / 1.2 | 6.3 / 3.3 | 6.3 / 3.4 | 6.3 / 3.3 | 6.3 / 3.3 | 54% |

The other four are `examples/`' own: `gearbox`, `classroom`, `diorama` and `ripple` ask for their lamps' shadows in their scripts, so "both off" doesn't take those away, and their columns are nearly alike.

| 4K | 48th | both off | both on |
|---|---:|---:|---:|
| `container_port` | 23.3 / 8.7 | 16.8 / 9.4 | refused / 65.7* |
| `gearbox` | 16.8 / 7.6 | 68.6 / 48.2 | 68.8 / 48.0 |
| `classroom` | 8.2 / 3.8 | 24.3 / 18.6 | 24.5 / 19.1 |
| `hub_gear` | 37.8 / 12.8 | 25.8 / 11.0 | 91.7 / 48.2* |
| `forces` | 18.3 / 6.0 | 15.7 / 7.3 | 52.8 / 23.6* |
| `diorama` | 17.3 / 6.4 | 41.9 / 28.1 | 42.5 / 27.9 |
| `reading_room` | 75.2 / 31.2 | 26.9 / 15.2 | refused / 79.3 |
| `saddle` | 28.0 / 10.7 | 16.9 / 10.4 | 47.0 / 29.1 |
| `ripple` | 10.8 / 3.2 | 19.2 / 8.0 | 19.8 / 7.9 |

\* on the fifty-first with a frame's images in pieces of 4 GiB (`0fa6b50585`); the fiftieth lost the card there. The same build at 1080p with both on: `container_port` 39.9 / 25.9, `hub_gear` 28.9 / 16.8, `reading_room` 43.5 / 33.8, `forces` 23.3 / 10.2.

## How it was read

[Record](unseen/1/light-50.json), 2026-12-25 and 26, on `palladion-l4` under its lock: `palladion chunks` with the presets `master-1080p` and `master-4k` (8 shutter steps, or `--shutter-steps 1`), one daemon for each film and size, warmed for 12 s. Whole films once; at 4K packages over 17 MB only near frames 600 to 1200 and 2400 to 3000, so frames differ between rows there. One reading each, and the card at its limit of 72 W, so its clock moved between 1.2 and 1.5 GHz: differences under a tenth say nothing. "Both on" is a package built with `DEFAULT_FILL`,
`DEFAULT_SHADOWS` and `DEFAULT_SKY_SHADOWS` of `python/palladion/core/lighting.py` set.
