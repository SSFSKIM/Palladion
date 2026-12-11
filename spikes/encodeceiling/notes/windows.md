# Window plans (draft; sized after the harnesses are proven untimed)

## Untimed slots (L4, mini) — no figures taken
- copy clips (FFV1 yuv420p) and expand to raw I420 in ~/.local/share/palladion-encodeceiling/src/
- quality sweep: every encoder/preset at 3 QP/CQ points over the 4 content clips x 2 sizes, `--quality-only`;
  streams fetched back, VMAF/PSNR computed on palladion-cpu (`quality/measure.py`)
- verify runs (decode-and-compare) of each route, incl. the induced order failure
- skip-picture tool on hardware streams (NVENC, VideoToolbox)

## L4 timed (~60 min, one block, tools/measure, uptime token recorded)
1. NVENC HEVC P1/P3/P5/P7 (hq; uhq at P7 if accepted), AV1 P1/P4/P7, H.264 P1/P4; 1080p and 4K;
   sessions 1 and 2; split auto/off/forced-2. Content: math + illus (NVENC speed is near content-blind: checked on 2).
2. Software on the CPU: x265 ultrafast..medium, SVT-AV1 presets 8..12, x264 veryfast; 28 threads and 8 threads.
3. NVENC 2 sessions + software encoder concurrently (does the CPU encoder slow NVENC's feed?).
4. Skip route: foundation_seams' 343 distinct pictures of 1696 frames encoded + skip insertion, end to end.
5. Production end to end: `foundation_seams` master-4k, hardware sink, one run.

## mini timed (~60 min, `tools/gate hold mac --timed`)
1. VT HEVC/H.264: default vs PrioritizeEncodingSpeedOverQuality vs RealTime; 1/2/3 sessions; 1080p, 4K.
2. ProRes 422 Proxy/LT/422/HQ/4444; 1/2/4 sessions; with and without file write.
3. Concurrent HEVC + ProRes sessions (separate engines?).
4. Software x265/SVT-AV1 on the 12 cores alone and beside VT.
5. Skip route on foundation_seams; production end to end (foundation_seams master-4k hardware sink).

## Software-encoder retime (after the 2026-12-11 premerge; input now colour-tagged)
SW='SWLOOP=9 MAX_LOAD=3 SW_CLIPS="math-manim-1080p:1920x1080:2400 illus-1080p:1920x1080:1180 3d-1080p:1920x1080:1200 math-manim-2160p:3840x2160:600 illus-2160p:3840x2160:240 3d-2160p:3840x2160:240" BESIDE_FRAMES=4800'
- mini: tools/gate hold mac --timed --timeout 15 -- "$SW tools/measure spikes/encodeceiling/window/host.sh sw"
- L4:   H=$(tools/l4 hold --for 20m --reason "encode-ceiling: software retime (timed)"); T=$(tools/l4 token);
        tools/on l4 "TOKEN=$T $SW tools/measure spikes/encodeceiling/window/host.sh sw"; tools/l4 release $H
