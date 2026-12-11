# C1's list of RHI / Tier 0 / frame production / per-frame CPU limits (relayed 2026-12-10 via the landing session)

Source quality (C1's words): a sweep by a sonnet agent of the K1 to K9 reports, the composite plan, code
comments, issue #2 and the open issues, with line references. C1 checked the four items marked (v) in the
code and corrected one; the others were not re-read. KN = docs/doperpowers/ledgers/2026-12-05-p1-c1-kN-report.md;
items marked * are only in code or an issue, in no report.

## RHI interface and backends
1. Metal timestamps did not bracket work until each one ended its command buffer and ordered the queue; caps of 256 per encoder and 768 in flight followed, a pair costs 1.8 to 5.6 us on the mini (17 to 40% on short passes), so per-pass splits perturb what they measure (K2 L190-196, L244-293; rhi.h L553-578).
2. A Metal queued wait times out silently after about 4 s and withholds a commit's feedback, which shaped the failed-submission design; Vulkan reports no per-submission error at all (K2 L141-178).
3. A pass must perform every write it declares (derived synchronisation). Consumers bent to it: Tier 0 skips empty dispatches and ships two resolve modules because Slang's Metal output hands every entry point every parameter block; the expression pre-pass has thread 0 rewrite a normal and the flags pass write every word (K5 L134; K6 L29-35; shaders/expr/expr_interp.slang).
4. No encoder or submission identity at record time: reusing a dropped surface's buffers (a tape edit 1.63 to 0.35 ms on the L4) was measured and not built; no CPU-gated producer wait; no hook to hold a submission, so the Vulkan stall abort is untested (K8 L87-101; K7 L198-204).
5. Layouts restricted so both backends agree: every payload an array of 4-byte scalars, StructuredBuffer<float3> refused, copy-queue copies only colour textures at 4-byte offsets (K2 L27-54).
6. A Vulkan layout change is a full barrier, 1.5 to 2.5 us each on light frames, three per shutter step; one allocation per resource, no sub-allocator (K2 L125-133, L375-380).
7. Pipeline cache: read at device creation, written only at destruction (rhi.h L728, v). * The daemon's device is a never-destroyed singleton and no non-test code sets pipelineCache (cpp/daemon/jobs/src/jobs.cpp L66-80, v by grep), so the daemon runs without it. The Metal archive keeps the last device's pipelines only and the tile pass's are not looked up in it (K6 L685). First use: about 1.1 s warm-up of a timed run; a kernel 10 to 18 ms per edit; * card pipelines compile at the first card frame (issue #240).
8. Backend differences the interface does not hide: Metal tan, atan2, tanh edge values; no `precise` from Slang on Metal; * emitted SPIR-V kernels carry no NoContraction (issue #261); SV_Position.z under sample-rate shading; the rasteriser's 1/256 px snap turns a few ulps of a backend's own sin into a flipped sample or a seam crack (K6 L690-721; issue #2 comment 7602796948).
9. * From today's K8.s rows, in no report yet: the L4's GPU timestamps step by 1.024 us; in a compute pass, work placed on one lane per row costs about 16 times the same work on contiguous threads, and an integer modulo on every thread costs 2 to 5 us per 2^20 threads on Apple GPUs.
10. Shared-device limits: NVIDIA's static-TLS limit fails the 27th device (rhi.h L875); a null beginCommands() is dereferenced at four sites (issue #2 comment 7587403952).

## Tier 0
1. The resolve is bound by storing Y5: 16 bytes a pixel a step, about twice S1's GPU time at 4K; 12-byte records and skipping untouched tiles (over 97%) were measured and not built; the entity buffer adds 22 to 30% on the L4 (K5 L98-117).
2. Shader and CPU mirror could not be made bit-identical in float: complex tiles use 2^-24 fixed point and a product form that blocks FMA fusion (K5 L132-141).
3. The CPU strip build is 1.1 to 2.9 ms per 1080p frame on the L4, which is CPU-bound there while the mini is GPU-bound; the best wide-tile width is 64 on the L4 and 8 on the mini (K5 L61, L128).
4. Open coverage limits: one draw's self-overlap masks about 280 tiles a frame; a far curve crossing the frame emits about 8,000 segments; * a closed two-point subpath is stroked as two contours (issue #257).
5. Card glyph coverage pays for backend agreement: +17.9% on the mini's tile variant, +2.4% on the L4 (K6 L794-823; issues #234, #235, #238, #239).

## Frame production and threading
1. Everything on the CPU side of a frame runs on one recording thread inside submit, and a device records one encoder at a time (cpp/render/frame/src/frame.cpp; rhi.h L510). cpu_submit_ns is one undivided number: 0.45 ms at one step, 3.05 ms at eight on the mini (K6 L212). No split by phase and no multi-threaded recording experiment exists.
2. * The frame renderer creates its composite and backdrop bind groups per step every frame and destroys them at the next (frame.cpp L520-530, L567, L680, v). Tier 0's resolve keeps its groups (gpu_resolve.cpp L285-291, v; the sweep had this one wrong). No measurement of the cost.
3. The frame-cache write is about 1.4 ms a frame on the recording thread and untimed by the cost tool; no setting came within 15% of no cache on the L4, so it stays off (K9 L160-164).
4. On any device error the daemon drops its renderers and the job fails whole (K2 L154).

## Per-frame CPU path
1. On 10^4 static paths the frame key was about 40% of a frame and validation 16%; what remains at eight steps is eight canonical encodings of about 3 MB each (K1.f report L58-95).
2. Evaluation cost about 2.4 us a node a shutter step, moving or not, before the static path; after it, 10^4 paths at one step leave realize about 5 ms, serialisation 3, keys 4. Reuse is within a frame only (perf/workloads/static_paths/README.md).
3. * The mask over an unbaked read refuses some buildable scenes (issue #241).

Looked for and not found: a measured bind-group or descriptor cost, Vulkan pipeline creation time apart from the kernel figures, any recording on more than one thread.
