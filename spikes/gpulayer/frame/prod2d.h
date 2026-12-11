// The production reference of spike B's 2D path: the same frame as frame2d.h, through production's own code on
// palladion::rhi. Tier 0's GpuResolve (with frame slots) resolves the strips into Y5; production's composite module
// (composite_2d_one) runs with a bind group made per frame, as FrameRenderer::composite makes it, into an RGBA8 target
// per slot, with the uniforms FrameRenderer::write_uniforms writes for one step; read() copies the target to a
// readback buffer and waits, as FrameRenderer::read does. It is FrameRenderer's 2D-only, one-step frame for display
// lists that are not snapshots (W-math); for packages the harness also runs FrameRenderer itself, so the chain
// FrameRenderer == reference == layer is shown on the same frames.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "palladion/render/tier0/strips.h"
#include "palladion/rhi/rhi.h"

namespace pgl {

class Prod2D {
public:
    // `slots`: frames in flight (FrameSlots), as the preset's frames_in_flight.
    Prod2D(palladion::rhi::Device&, uint32_t width, uint32_t height, uint32_t slots);
    ~Prod2D();
    Prod2D(const Prod2D&) = delete;
    Prod2D& operator=(const Prod2D&) = delete;

    // Records and submits one frame (one step) on the next slot, blocking only while every slot is in flight; returns
    // the slot. `background`: display-linear, half-representable (Tier1Pass::background_linear's rule).
    uint32_t submit(const palladion::render::tier0::StripBuffer&, const std::array<float, 3>& background, uint32_t viewId);
    // Waits for the slot's frame (FrameRenderer::finish for a 2D frame: wait, then failedBetween).
    void finish(uint32_t slot);
    // FrameRenderer::read: copies the slot's target to the readback buffer, submits, waits, and copies the rows.
    void read(uint32_t slot, std::vector<uint8_t>& rgba8);
    palladion::rhi::SubmitSerial serial(uint32_t slot) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace pgl
