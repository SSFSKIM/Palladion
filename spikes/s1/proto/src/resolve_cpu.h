#pragma once
#include <vector>
#include "strips.h"
namespace s1 {
// Resolve one target (images = the output pool of depth+1). Outputs premultiplied rgba and the
// alpha at the four standard 4x MSAA positions, both float, w*h*4 over the target rect.
void resolve_target_cpu(const FrameBuffers& fb, int target, const std::vector<uint32_t>* images, int kf,
                        std::vector<float>& rgba, std::vector<float>& b4, uint64_t* overflows, ThreadPool* pool);
void apply_filter_cpu(const Target& T, std::vector<float>& rgba, ThreadPool* pool, bool exact);
// Whole frame: layers (resolve, filter, store as rgba8+b4 like the GPU), then root.
void resolve_frame_cpu(const FrameBuffers& fb, int kf, std::vector<float>& rgba, std::vector<float>& b4,
                       uint64_t* overflows, ThreadPool* pool, bool exact_filters = false);
}
