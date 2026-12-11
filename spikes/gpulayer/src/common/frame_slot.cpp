// FrameSlot (palladion/gpu/gpu.h): the memory one frame owns while it is in flight.
#include <stdexcept>

#include "base.h"

namespace palladion::gpu {

FrameSlot::FrameSlot(Device& d, uint64_t scratchBytes, uint64_t readbackBytes) : dev_(d) {
    if (scratchBytes && !(scratch_ = dev_.createArena({scratchBytes, Memory::Scratch, "frame.scratch"})))
        throw std::runtime_error("FrameSlot: scratch arena");
    if (readbackBytes && !(readback_ = dev_.createArena({readbackBytes, Memory::Readback, "frame.readback"})))
        throw std::runtime_error("FrameSlot: readback arena");
}

FrameSlot::~FrameSlot() {
    for (Region* r : regions_) dev_.destroy(r);
    for (Texture* t : textures_) dev_.destroy(t);
    if (scratch_) dev_.destroy(scratch_);
    if (readback_) dev_.destroy(readback_);
}

static Region* bump(Device& d, Arena* a, uint64_t& at, uint64_t bytes, const char* label) {
    if (!a) throw std::logic_error("FrameSlot: no arena of that memory");
    const uint64_t size = (bytes + 255) / 256 * 256;
    if (at + size > a->desc.size) throw std::length_error("FrameSlot: arena full");
    Region* r = d.createRegion(a, at, size, label);
    if (!r) throw std::runtime_error("FrameSlot: region");
    r->ownership = Ownership::FrameLocal;
    static_cast<detail::RegionBase*>(r)->sync.dead.store(true, std::memory_order_release);
    at += size;
    return r;
}

Region* FrameSlot::scratch(uint64_t bytes, const char* label) {
    regions_.push_back(bump(dev_, scratch_, scratchAt_, bytes, label));
    return regions_.back();
}

Region* FrameSlot::readback(uint64_t bytes, const char* label) {
    regions_.push_back(bump(dev_, readback_, readbackAt_, bytes, label));
    return regions_.back();
}

Texture* FrameSlot::texture(const TextureDesc& d) {
    Texture* t = dev_.createTexture(d);
    if (!t) throw std::runtime_error("FrameSlot: texture");
    t->ownership = Ownership::FrameLocal;
    static_cast<detail::TextureBase*>(t)->sync.dead.store(true, std::memory_order_release);
    textures_.push_back(t);
    return t;
}

void FrameSlot::acquire() {
    if (last_) dev_.settle(last_);
    // The slot's last frame completed: its contents are dead for the next frame (sync.h, ResourceSync::dead).
    for (Region* r : regions_) static_cast<detail::RegionBase*>(r)->sync.dead.store(true, std::memory_order_release);
    for (Texture* t : textures_) static_cast<detail::TextureBase*>(t)->sync.dead.store(true, std::memory_order_release);
}

}  // namespace palladion::gpu
