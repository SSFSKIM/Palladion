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

## State (2026-12-11 15:10Z)
- [x] timed: mini 13:23–13:51Z (VT matrix, software, K processes, end to end) and software supplement; L4 13:45–14:06Z
      and software retime 14:57–15:00Z (colour-tagged input)
- [x] quality: NVENC 234 streams, VT 120 streams (PSNR all; VMAF on 4K HEVC/H.264), software 144 encodes (re-encoded
      with tagged input); VMAF compares decoded raw with source by index (the first pass is discarded)
- [x] findings report written: docs/doperpowers/ledgers/2026-12-10-archrev-encode-ceiling-findings.md
- [ ] mini software retime (10 min, `notes/windows.md`), waiting for the dispatcher's word
