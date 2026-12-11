# Encode-ceiling spike — status

Question: the highest rate each reference machine (mini = M2 Pro, palladion-l4 = NVIDIA L4) turns rendered
frames into a finished file at master quality, by which means, and what the output stage must be to reach it.
Findings report (end): `docs/doperpowers/ledgers/2026-12-10-archrev-encode-ceiling-findings.md`.
Branch `spike/encode-ceiling`, local only, never pushed.

## Where things are
- `nvenc/` — `nvceil`: NVENC harness (frames resident in CUDA memory, N sessions / closed-GOP chunks, split-frame,
  presets, rc, input-ring and order probes, decode-and-compare verify). Proven untimed on the L4.
- `vt/` — `vtceil`: VideoToolbox harness (IOSurface frames resident, N sessions, HEVC/H.264/ProRes, ring probe,
  verify). Proven untimed on the mini (selftest 26/27 then fixed; ring probe pass).
- `bitstream/` — static-run tools: HEVC skip pictures, H.264 P-skip, AV1 show_existing_frame, MP4 durations.
  54/54 CPU proofs, 16/16 hardware-decode proofs on this Mac.
- `quality/` — `measure.py` (VMAF/PSNR/bitrate), `sw_sweep.sh` (software encoders' quality sweep).
- `tools/` — sources (`rgb2i420.py` = production's conversion, `make_clip.sh`), `kproc.py` (K daemons),
  `static_runs.py`, `manim_static.py`, Linux tool build.
- `window/` — `host.sh` (the timed batch per host), `quality.sh` (untimed quality encodes), matrices.
- Data (never committed): `~/.local/share/palladion-encodeceiling/` on each host.

## State (2026-12-11 06:45Z)
- [x] sources: owner Manim scene (calcab area-between-curves S03, 1080p60/4K60), W-illus (Blend2D), engine
      vertex_form / expr_surface / foundation_seams (master-1080p / master-4k); clips on mini, L4, palladion-cpu
- [x] harnesses proven untimed; release builds of this checkout on mini and L4; packages built there
- [~] software quality sweep running on palladion-cpu; exact static share of owner chapters rendering here
- [ ] untimed quality encodes (NVENC, VT) — need a ~15 min gap per host
- [ ] timed window (booked ~09:15Z): L4 25 min, mini 30 min — `window/host.sh`
- Hosts closed to this spike until the dispatcher opens them.
