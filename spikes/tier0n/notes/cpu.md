# C0+ — the CPU control (spike/tier0-native, branch spike/tier0-native-cpu)

The honest baseline in both directions: production Tier 0 as built, and the best CPU-strip variant reachable
cheaply, so a GPU candidate's gain splits into "moved to the GPU" and "the CPU path was not finished".
Everything here computes production's function: every check compares against production's StripBuilder.

## What is built (`spikes/tier0n/cpu/`)

| piece | what |
|---|---|
| `src/prof_strips.cpp` (`ProfBuilder`) | production's strips.cpp with stage timers (prepare, flatten, bucket and its serial part, rows split into pieces / sort / tiles / emit, assembly) |
| `src/fast_strips.cpp` (`FastBuilder`) | the same function restructured (list in `include/tier0n/cpu/fast.h`): spin-then-sleep pool (`pool.h`), validation in parallel chunks, flatten + bucket fused per item with no allocation per path (`src/flat.cpp` is production's flatten with a caller-owned buffer), per-row item lists built in parallel, rows heaviest first, touched tiles by stamps (no sort + unique), deltas and (tile, piece) pairs ordered by insertion or counting sort (stable, so production's order to the element), per-thread and per-row state on separate cache lines, output written once in parallel into its final layout: production's arrays, or a caller's region laid out as GpuResolve packs a step (`UploadSink`: mapped GPU memory) |
| `src/reuse.cpp` (`ReusingBuilder`) | coverage reuse across frames: a 128-bit geometry key (frame size, mode, width, tolerance, pattern, per draw a "shows" bit and for a draw that shows its path hash, device transform and rule); equal key: the cached strips are kept and only the paints table is recomputed (48 B a draw that shows); equal paints too: nothing changes. Over production's builder (`--production`, the control) or the fast one |
| `tools/bench.cpp` (`tier0n-cpu-bench`) | production, ProfBuilder and FastBuilder per stage on a PDL, with `--check` (tier0n::compare against production on every frame) |
| `tools/frames.cpp` (`tier0n-cpu-frames`) | `classes`: the three frame classes (nothing changed, paint only, geometry changed) through the reusing builder, every frame compared with a fresh production build; a sequence mode with `--trace` (class per frame, strips and the CPU mirror's overlay against a fresh build); `identity`: hashes of strips and overlay over thread counts, shuffled order and a repeat, against production |
| `tools/upload_vk.cpp` (`tier0n-cpu-upload`, Linux) | raw Vulkan around production's resolve SPIR-V: strips delivered four ways (staging = production's packing + copy; host = written by the builder into mapped system memory the resolve reads over PCIe; rebar = into device-local host-visible memory; transfer = mapped staging + a copy on the transfer queue); CPU build ms, upload bytes, GPU ms at a sustained clock, pipelined rate, and the first frame against the CPU mirror (FD15) |
| `CMakeLists.txt` | targets above; `tier0n-cpu-bench-prof` is the fast builder with cycle counters in the rows phase |

Run (from a worktree, inside tools/env): `build/release/bin/tier0n-cpu-bench <pdl> --scales 1,2 --threads 1,8,0 --check`;
`tier0n-cpu-frames classes <pdl> <pdl-paint> [--production] [--content]`; `tier0n-cpu-frames identity <pdl>`.

## Checks (all untimed)

(filled in below as they run)

## Production's profile (palladion-cpu, Zen 5, 16 cores / 32 threads, untimed)

(filled in below)

## Open

(filled in below)
