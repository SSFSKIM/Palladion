# Encode-ceiling spike — status

Question: the highest rate each reference machine (mini = M2 Pro, palladion-l4 = NVIDIA L4) turns rendered
frames into a finished file at master quality, by which means, and what the output stage must be to reach it.
Findings report (end): `docs/doperpowers/ledgers/2026-12-10-archrev-encode-ceiling-findings.md`.
Branch `spike/encode-ceiling`, local only, never pushed.

## Where things are
- `nvenc/` — `nvceil`: NVENC harness, frames resident in CUDA memory, N sessions / chunks, SFE, presets, rc.
- `vt/` — `vtceil`: VideoToolbox harness, IOSurface frames resident, N sessions, HEVC/H.264/ProRes.
- `bitstream/` — static-run tools: HEVC skip pictures, AV1 show_existing_frame, MP4 sample durations.
- `quality/` — VMAF / PSNR / bitrate scripts.
- `tools/` — source preparation, Linux tooling build (ffmpeg + x264/x265/SVT-AV1/libvmaf).
- Data (never committed): `~/.local/share/palladion-encodeceiling/` on each host.

## State (2026-12-10)
- [~] sources: illus (W-illus, Blend2D) done; engine renders (vertex_form, expr_surface, foundation_seams) done, clips converting; owner Manim scene (calcab area-between-curves S03) rendered 1080p60+4K60
- [ ] harnesses built and untimed-correct on this Mac / palladion-cpu
- [ ] window plan sent to dispatcher
- mini, palladion-l4: closed to this spike until the dispatcher frees them
