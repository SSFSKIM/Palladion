#pragma once
#include "oracle.h"
#include "palladion/gpu/testkit.h"
#include "palladion/shaders/pld_sparse_video_shaders.h"

namespace palladion::sparse {
using Saved = std::shared_ptr<gpu::Product>;
struct alignas(16) Reader {
    float y[4], cb[4], cr[4];
    U w,h,pitch,patched;
    B nv12, directory, base, strip, luma, chroma;
};
Reader constants(Scene, bool);
gpu::TextureDesc rgba(U, U);
void equal_bytes(const char*, const Bytes&, const Bytes&);
void scatter(gpu::Device&, Scene, U, const Saved&, Bytes&);
}
