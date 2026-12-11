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

## Interim findings (untimed or off-host; not yet verdict figures)
- Software quality sweep (palladion-cpu, 144 encodes): math content is tiny (0.2–1 Mb/s at 4K for x265 q22) and
  saturates VMAF (4K model 99.8–100); illus and 3d discriminate presets. PSNR is capped at 60 dB by libvmaf.
- Exact static share of the owner's Manim scenes (rendered at 60 fps; PNG runs over movie frames): calcab
  S01–S04 code 39–55 % of frames as distinct pictures (skip route ~1.8–2.6x); engine foundation_seams 20 %
  (4.9x). Decoded-md5 survey of published finals is invalid (lossy refinement makes static frames differ).
- Untimed indications on the mini: VT HEVC 1080p 197 fps (1 session) vs 181 (2): no gain from sessions;
  speed+realtime 308 fps; ProRes 422 HQ 4K 426 fps (2 sessions); HEVC and ProRes engines run concurrently
  (198 + 630 fps at 1080p). VT holds at most 9 surfaces (HEVC/H.264), releases in submission order without
  reordering. NVENC: no input-ring limit to 600; slot order free; ring >= bframes + lookahead + 2.
- Skip route: HEVC needs one active reference (NVENC `--refs 1`); AV1 repeat = 5-byte show_existing TU;
  YouTube docs silent on VFR; ProRes and HEVC listed as supported upload formats, AV1 not listed.
