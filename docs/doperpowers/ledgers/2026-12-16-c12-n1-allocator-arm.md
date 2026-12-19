# C12 N1: the allocator arm, and the refaults left after C3's #506 (2026-12-16, untimed)

**Question (the Phase 1 writer, through C12's writer).** palladiond sets no allocator settings, so every Linux render runs on glibc's defaults. In M4's slices, three glibc tunables took production's deep scene from 121 to 92 ms. Two questions follow:
- Should the daemon set those tunables itself?
- If so, at what memory cost?

**Ruling (the Phase 1 writer, 2026-12-16).** No daemon row. The two allocation sites named below become one row, written by N1 as #506's follow-on, and C3 reviews it.

**Where the figures come from.**
- palladion-eng1, untimed, at a shared load of 3–12, so the times are indicative.
- Each row is `pld-scene cost` (production and N1) under `/usr/bin/time -v`.
- Columns: production's later frames, N1's later frames, peak RSS (VmHWM), RSS after the frames (VmRSS), and the process's minor faults.
- Packages: M4's verdict set plus the deep vertical-zoom tiling at 7,143 glyphs, at 1 and 8 steps.
- The tool flag (`PLD_SCENE_MALLOPT`, `PLD_SCENE_RSS`) lived on the branches `c12/n1-alloc-arm` and `c12/n1-alloc-506`, deleted after this record.

**Arms.**
- `default`: glibc's defaults.
- `env`: `GLIBC_TUNABLES=glibc.malloc.mmap_threshold=4294967296:glibc.malloc.trim_threshold=4294967296:glibc.malloc.top_pad=1073741824`.
- `mallopt`: the same three settings by `mallopt` at startup. mallopt takes an int, so the two thresholds are INT_MAX.
- `mmap`: `mallopt(M_MMAP_THRESHOLD, INT_MAX)` alone.
- `notrim`: as `mallopt`, but with `M_TRIM_THRESHOLD` at -1, which disables trimming (mallopt(3)).

## On M4 before #506 (`c12/n1-m4`, 23:07–23:15Z)

The mmap arm ran at load about 12, and the others at load about 3.

| package | steps | arm | production ms (later frames) | vs default | N1 later frames ms | peak RSS MB | RSS after the frames MB | minor faults (process) |
|---|---|---|---|---|---|---|---|---|
| camera_grid | 1 | default | 0.8487 | 1.000 | 0.003215 | 13 | 10 | 2268 |
| camera_grid | 1 | env | 0.8445 | 0.995 | 0.003110 | 13 | 13 | 1996 |
| camera_grid | 1 | mallopt | 0.8448 | 0.995 | 0.003289 | 14 | 14 | 1998 |
| camera_grid | 1 | mmap | 1.0144 | 1.195 | 0.003362 | 13 | 13 | 118782 |
| camera_grid | 8 | default | 4.6027 | 1.000 | 0.010211 | 21 | 9 | 340851 |
| camera_grid | 8 | env | 4.3646 | 0.948 | 0.010358 | 22 | 22 | 4013 |
| camera_grid | 8 | mallopt | 4.0690 | 0.884 | 0.010539 | 22 | 22 | 4013 |
| camera_grid | 8 | mmap | 3.3314 | 0.724 | 0.011415 | 21 | 13 | 411676 |
| foundation_seams | 1 | default | 0.0636 | 1.000 | 0.005056 | 8 | 7 | 524 |
| foundation_seams | 1 | env | 0.0640 | 1.006 | 0.005086 | 8 | 8 | 475 |
| foundation_seams | 1 | mallopt | 0.0636 | 0.999 | 0.004922 | 8 | 8 | 474 |
| foundation_seams | 1 | mmap | 0.0508 | 0.799 | 0.004018 | 8 | 8 | 474 |
| foundation_seams | 8 | default | 0.1175 | 1.000 | 0.012271 | 8 | 8 | 19075 |
| foundation_seams | 8 | env | 0.1074 | 0.914 | 0.011971 | 8 | 8 | 555 |
| foundation_seams | 8 | mallopt | 0.1090 | 0.928 | 0.012308 | 8 | 8 | 554 |
| foundation_seams | 8 | mmap | 0.0893 | 0.760 | 0.009544 | 8 | 8 | 30730 |
| glyph_tiling_7143_glyph | 1 | default | 130.5174 | 1.000 | 0.001235 | 1331 | 125 | 2543904 |
| glyph_tiling_7143_glyph | 1 | env | 113.5576 | 0.870 | 0.001227 | 1447 | 1447 | 368855 |
| glyph_tiling_7143_glyph | 1 | mallopt | 114.3153 | 0.876 | 0.001240 | 1446 | 1446 | 368854 |
| glyph_tiling_7143_glyph | 1 | mmap | 97.6321 | 0.748 | 0.001242 | 1446 | 677 | 504414 |
| glyph_tiling_7143_glyph | 8 | default | 120.4911 | 1.000 | 0.001289 | 1332 | 124 | 2543905 |
| glyph_tiling_7143_glyph | 8 | env | 93.0034 | 0.772 | 0.001269 | 1446 | 1446 | 368854 |
| glyph_tiling_7143_glyph | 8 | mallopt | 95.9202 | 0.796 | 0.001271 | 1447 | 1447 | 368855 |
| glyph_tiling_7143_glyph | 8 | mmap | 98.4828 | 0.817 | 0.001318 | 1447 | 677 | 504416 |
| glyph_tiling_vzoom_deep_7143 | 1 | default | 102.8528 | 1.000 | 37.851582 | 1959 | 261 | 2990971 |
| glyph_tiling_vzoom_deep_7143 | 1 | env | 68.5400 | 0.666 | 37.227745 | 2191 | 2191 | 559424 |
| glyph_tiling_vzoom_deep_7143 | 1 | mallopt | 68.6797 | 0.668 | 37.038147 | 2191 | 2055 | 559422 |
| glyph_tiling_vzoom_deep_7143 | 1 | mmap | 100.5141 | 0.977 | 39.434894 | 2190 | 756 | 2725519 |
| glyph_tiling_vzoom_deep_7143 | 8 | default | 621.7502 | 1.000 | 289.734134 | 3089 | 260 | 16743466 |
| glyph_tiling_vzoom_deep_7143 | 8 | env | 335.2222 | 0.539 | 294.322312 | 3301 | 3301 | 843610 |
| glyph_tiling_vzoom_deep_7143 | 8 | mallopt | 385.9834 | 0.621 | 290.325000 | 3301 | 1957 | 3787786 |
| glyph_tiling_vzoom_deep_7143 | 8 | mmap | 621.6904 | 1.000 | 325.870858 | 3301 | 756 | 16366544 |
| morph_algebra | 1 | default | 0.1052 | 1.000 | 0.030686 | 18 | 17 | 3397 |
| morph_algebra | 1 | env | 0.1011 | 0.961 | 0.030413 | 18 | 18 | 3009 |
| morph_algebra | 1 | mallopt | 0.1017 | 0.966 | 0.030046 | 18 | 18 | 3010 |
| morph_algebra | 1 | mmap | 0.1370 | 1.303 | 0.032037 | 18 | 18 | 22321 |
| morph_algebra | 8 | default | 0.2382 | 1.000 | 0.228431 | 72 | 72 | 17451 |
| morph_algebra | 8 | env | 0.2371 | 0.995 | 0.232989 | 73 | 73 | 17065 |
| morph_algebra | 8 | mallopt | 0.2330 | 0.978 | 0.233992 | 73 | 73 | 17066 |
| morph_algebra | 8 | mmap | 0.2788 | 1.171 | 0.231679 | 73 | 72 | 25059 |
| static_paths | 1 | default | 13.5245 | 1.000 | 0.001265 | 142 | 56 | 50494 |
| static_paths | 1 | env | 13.2808 | 0.982 | 0.001238 | 144 | 144 | 35381 |
| static_paths | 1 | mallopt | 14.7944 | 1.094 | 0.001218 | 144 | 144 | 35383 |
| static_paths | 1 | mmap | 14.1264 | 1.045 | 0.001238 | 144 | 66 | 44279 |
| static_paths | 8 | default | 13.6082 | 1.000 | 0.001295 | 142 | 56 | 50492 |
| static_paths | 8 | env | 14.5952 | 1.073 | 0.001349 | 144 | 144 | 35382 |
| static_paths | 8 | mallopt | 14.0292 | 1.031 | 0.001283 | 144 | 144 | 35382 |
| static_paths | 8 | mmap | 13.8181 | 1.015 | 0.001314 | 144 | 66 | 44278 |
| vertex_form | 1 | default | 0.0882 | 1.000 | 0.032793 | 15 | 15 | 2599 |
| vertex_form | 1 | env | 0.0887 | 1.006 | 0.032202 | 15 | 15 | 2415 |
| vertex_form | 1 | mallopt | 0.0886 | 1.005 | 0.033374 | 15 | 15 | 2418 |
| vertex_form | 1 | mmap | 0.0900 | 1.020 | 0.034767 | 16 | 16 | 2694 |
| vertex_form | 8 | default | 0.4889 | 1.000 | 0.259826 | 60 | 60 | 14058 |
| vertex_form | 8 | env | 0.4890 | 1.000 | 0.257825 | 60 | 60 | 13873 |
| vertex_form | 8 | mallopt | 0.4939 | 1.010 | 0.258396 | 60 | 60 | 13872 |
| vertex_form | 8 | mmap | 0.3731 | 0.763 | 0.187575 | 60 | 60 | 14150 |
| w_math | 1 | default | 3.2502 | 1.000 | 0.221918 | 64 | 46 | 19114 |
| w_math | 1 | env | 3.1837 | 0.980 | 0.216485 | 67 | 67 | 15682 |
| w_math | 1 | mallopt | 3.0981 | 0.953 | 0.147428 | 67 | 67 | 15678 |
| w_math | 1 | mmap | 3.6881 | 1.135 | 0.175583 | 67 | 47 | 1060881 |
| w_math | 8 | default | 7.1674 | 1.000 | 1.464991 | 75 | 57 | 21724 |
| w_math | 8 | env | 7.4908 | 1.045 | 1.969055 | 75 | 75 | 17687 |
| w_math | 8 | mallopt | 6.6783 | 0.932 | 1.281742 | 75 | 75 | 17688 |
| w_math | 8 | mmap | 8.8566 | 1.236 | 2.199513 | 75 | 75 | 1657918 |

Read:
- **mmap alone does not stop the deep scene's refaults.** At its default, trimming hands the freed heap top back after each frame, so it is faulted again.
- **The int-limited mallopt arm trims a heap top past 2 GiB.** That shows as 3.79M faults at 8 steps. A daemon would use -1.

## On M4 with #506 (`c12/n1-m4-506` at `595c88aaa`, 23:17–23:25Z): the residual

| package | steps | arm | production ms (later frames) | vs default | N1 later frames ms | peak RSS MB | RSS after the frames MB | minor faults (process) |
|---|---|---|---|---|---|---|---|---|
| camera_grid | 1 | default | 0.7844 | 1.000 | 0.003286 | 13 | 10 | 2269 |
| camera_grid | 1 | notrim | 0.7864 | 1.003 | 0.003290 | 14 | 14 | 2001 |
| camera_grid | 8 | default | 4.5187 | 1.000 | 0.011475 | 21 | 11 | 234325 |
| camera_grid | 8 | notrim | 3.6831 | 0.815 | 0.010906 | 22 | 22 | 4014 |
| foundation_seams | 1 | default | 0.0660 | 1.000 | 0.005108 | 8 | 7 | 541 |
| foundation_seams | 1 | notrim | 0.0659 | 0.998 | 0.005236 | 8 | 8 | 491 |
| foundation_seams | 8 | default | 0.1214 | 1.000 | 0.012596 | 8 | 8 | 16033 |
| foundation_seams | 8 | notrim | 0.1138 | 0.937 | 0.012399 | 8 | 8 | 567 |
| glyph_tiling_7143_glyph | 1 | default | 98.8981 | 1.000 | 0.001246 | 1332 | 125 | 635756 |
| glyph_tiling_7143_glyph | 1 | notrim | 98.2728 | 0.994 | 0.001269 | 1446 | 1446 | 368855 |
| glyph_tiling_7143_glyph | 8 | default | 100.0718 | 1.000 | 0.001307 | 1332 | 124 | 635751 |
| glyph_tiling_7143_glyph | 8 | notrim | 113.9568 | 1.139 | 0.001327 | 1446 | 1446 | 368856 |
| glyph_tiling_vzoom_deep_7143 | 1 | default | 80.9330 | 1.000 | 43.526152 | 1959 | 260 | 1082816 |
| glyph_tiling_vzoom_deep_7143 | 1 | notrim | 84.6841 | 1.046 | 44.060469 | 2191 | 2191 | 559425 |
| glyph_tiling_vzoom_deep_7143 | 8 | default | 553.0329 | 1.000 | 460.100954 | 3090 | 327 | 1383898 |
| glyph_tiling_vzoom_deep_7143 | 8 | notrim | 791.5464 | 1.431 | 558.189568 | 3301 | 3301 | 843610 |
| morph_algebra | 1 | default | 0.1084 | 1.000 | 0.025433 | 18 | 17 | 3451 |
| morph_algebra | 1 | notrim | 0.0690 | 0.637 | 0.021452 | 18 | 18 | 3062 |
| morph_algebra | 8 | default | 0.2527 | 1.000 | 0.235354 | 73 | 72 | 17560 |
| morph_algebra | 8 | notrim | 0.2533 | 1.002 | 0.233141 | 73 | 73 | 17172 |
| static_paths | 1 | default | 15.1437 | 1.000 | 0.001305 | 143 | 43 | 47008 |
| static_paths | 1 | notrim | 13.9505 | 0.921 | 0.001249 | 144 | 144 | 35384 |
| static_paths | 8 | default | 18.0414 | 1.000 | 0.001717 | 143 | 43 | 47010 |
| static_paths | 8 | notrim | 19.1004 | 1.059 | 0.001829 | 144 | 144 | 35384 |
| vertex_form | 1 | default | 0.0909 | 1.000 | 0.032908 | 15 | 15 | 2615 |
| vertex_form | 1 | notrim | 0.0892 | 0.982 | 0.033196 | 15 | 15 | 2431 |
| vertex_form | 8 | default | 0.4864 | 1.000 | 0.269554 | 60 | 60 | 14099 |
| vertex_form | 8 | notrim | 0.4995 | 1.027 | 0.266206 | 60 | 60 | 13914 |
| w_math | 1 | default | 2.0019 | 1.000 | 0.150735 | 68 | 34 | 20020 |
| w_math | 1 | notrim | 1.8124 | 0.905 | 0.147760 | 71 | 71 | 16582 |
| w_math | 8 | default | 7.1520 | 1.000 | 1.675570 | 81 | 63 | 23373 |
| w_math | 8 | notrim | 10.0391 | 1.404 | 2.034868 | 82 | 82 | 19343 |

After `malloc_trim(0)` at the end, RSS is back to 6–8 MB for every row of the notrim arm (1,446 MB before the trim on glyph tiling at 7,143 glyphs, 3,301 MB on the deep scene). So the high-water mark does return when the process trims.

## Where the remaining refaults come from

Method: `perf record -e page-faults --call-graph dwarf`, production alone (`cost --production-only`), at the residual's head. The faults made at evaluator creation happen once per open; the ones below recur every frame.

1. **camera_grid at 8 steps, frames 100–160.** Everything in this run is per frame: `realize()` (`cpp/eval/src/frame_snapshot.cpp`).
   - About 35% of the faults are in the copy of the finished snapshot into the returned `std::vector<unsigned char>` (`_M_assign_aux`).
   - About 30% are in the `FlatBufferBuilder` growing its buffer under `FrameSnapshot::Pack`: Draw2D, `AddStruct<Affine2f>`, `EndTable`.
   - Both are fresh allocations of about 1 MB every frame.
2. **[Corrected 2026-12-17: not a recurring site.]** The deep vertical-zoom tiling at 7,143 glyphs, 8 steps. `evaluate_steps` takes about 38% of all of the process's faults, roughly 23,000 faults (about 90 MB) a frame.
   - They come from the later steps' node copies (`scene.nodes.clear()`, `reserve`, `push_back(first.nodes[i])`, with `FrameSteps::release()` clearing the nodes).
   - #506 keeps the vectors, but each `EvaluatedNode`'s own heap members are freed and made again.
3. **Glyph tiling at 7,143 glyphs, 1 step.** Most faults are at creation (`read_graph`, `NodePrep`, `canonical_hash`). The per-frame share (about 13% of the total, under `snapshot`) sits at the first step's node fill and the snapshot output.

**The row that follows.**
- Site 1: a `FlatBufferBuilder` leased per evaluator and cleared between frames, with `realize()` writing into a buffer the caller can reuse.
- Site 2: copy-assignment into the existing `EvaluatedNode` elements.
- Proof:
  - byte identity over the package set with the self-check, with the tripwire re-recorded;
  - then a 12-seed pair on palladion-cpu, camera_grid at 8 steps and the deep scene at 8 steps, with peak RSS and RSS after the frames beside the times.

## Correction (2026-12-17, the follow-on row's measurement, palladion-eng1)

Item 2 above was misread, and the row did not change site 2.

At #506's head, production alone faults the same number of times on the deep tiling at 8 steps whatever the number of frames:
- 1 frame and 24 frames: 856,494 faults each.
- 240 shuffled frames: 856,579 faults.

So the `evaluate_steps` faults are the first frame's one-time fill of the step scratch, not a recurring cost. The 12-frame perf run above could not tell the two apart. `EvaluatedNode` owns no heap memory (its only pointer is the shared `geometry.path`), so copy-assignment would change nothing.

The residual table's deep-scene fault difference between default and notrim (1.38M against 0.84M) comes from trimming during evaluator creation, not from frames.

Site 1 is real and fixed on `c12/n1-eval-scratch` (`b4a22ed41`): a `FlatBufferBuilder` leased per evaluator. On camera_grid at 8 steps, production alone goes from 233,591 to 4,141 minor faults.
