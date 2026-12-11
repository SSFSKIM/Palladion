// Frame templates, slots and packs (palladion/gpu/gpu.h): the frame path, synchronised by ownership and by barriers
// derived once per template.
#include <algorithm>
#include <stdexcept>
#include <string>

#include "base.h"

namespace palladion::gpu {

using namespace detail;

uint32_t FrameTemplate::local(uint64_t bytes, Memory memory, const char* label) {
    if (finished_) throw std::logic_error("FrameTemplate: finished");
    if (memory != Memory::Scratch && memory != Memory::Readback)
        throw std::invalid_argument("FrameTemplate: a local lives in Scratch or Readback memory");
    Symbol s;
    s.kind = SymbolKind::Local;
    s.bytes = (bytes + 255) / 256 * 256;
    s.memory = memory;
    s.label = label;
    symbols_.push_back(s);
    return uint32_t(symbols_.size() - 1);
}

uint32_t FrameTemplate::localTexture(const TextureDesc& d) {
    if (finished_) throw std::logic_error("FrameTemplate: finished");
    Symbol s;
    s.kind = SymbolKind::LocalTexture;
    s.texture = d;
    s.label = d.label;
    symbols_.push_back(s);
    return uint32_t(symbols_.size() - 1);
}

uint32_t FrameTemplate::resident(Region* r) {
    if (finished_) throw std::logic_error("FrameTemplate: finished");
    Symbol s;
    s.kind = SymbolKind::Resident;
    s.region = r;
    s.label = r->label;
    symbols_.push_back(s);
    return uint32_t(symbols_.size() - 1);
}

uint32_t FrameTemplate::compute(std::span<const TemplateUse> uses, const char* label) {
    if (finished_) throw std::logic_error("FrameTemplate: finished");
    for (const TemplateUse& u : uses)
        if (u.symbol >= symbols_.size()) throw std::invalid_argument("FrameTemplate: no such symbol");
    Pass p;
    p.kind = PassKind::Compute;
    p.uses.assign(uses.begin(), uses.end());
    p.label = label;
    passes_.push_back(std::move(p));
    return uint32_t(passes_.size() - 1);
}

uint32_t FrameTemplate::copyTexture(uint32_t texture, uint32_t buffer, uint32_t bytesPerRow, const char* label) {
    if (texture >= symbols_.size() || symbols_[texture].kind != SymbolKind::LocalTexture || buffer >= symbols_.size() ||
        symbols_[buffer].kind != SymbolKind::Local)
        throw std::invalid_argument("FrameTemplate: copyTexture takes a local texture and a local buffer");
    Pass p;
    p.kind = PassKind::CopyTexture;
    p.uses = {{texture, Access::Read, kStageCopy}, {buffer, Access::Write, kStageCopy}};
    p.bytesPerRow = bytesPerRow;
    p.label = label;
    passes_.push_back(std::move(p));
    return uint32_t(passes_.size() - 1);
}

uint32_t FrameTemplate::copyBuffer(uint32_t src, uint32_t dst, uint64_t bytes, const char* label) {
    if (src >= symbols_.size() || dst >= symbols_.size() || symbols_[src].kind == SymbolKind::LocalTexture ||
        symbols_[dst].kind != SymbolKind::Local)
        throw std::invalid_argument("FrameTemplate: copyBuffer takes buffers and writes a local");
    Pass p;
    p.kind = PassKind::CopyBuffer;
    p.uses = {{src, Access::Read, kStageCopy}, {dst, Access::Write, kStageCopy}};
    p.bytes = bytes;
    p.label = label;
    passes_.push_back(std::move(p));
    return uint32_t(passes_.size() - 1);
}

uint32_t FrameTemplate::upload(uint32_t buffer, const char* label) {
    if (buffer >= symbols_.size() || symbols_[buffer].kind != SymbolKind::Local)
        throw std::invalid_argument("FrameTemplate: upload writes a local buffer");
    Pass p;
    p.kind = PassKind::Upload;
    p.uses = {{buffer, Access::Write, kStageCopy}};
    p.label = label;
    passes_.push_back(std::move(p));
    return uint32_t(passes_.size() - 1);
}

uint64_t FrameTemplate::localBytes(Memory m) const {
    uint64_t n = 0;
    for (const Symbol& s : symbols_)
        if (s.kind == SymbolKind::Local && s.memory == m) n += s.bytes;
    return n;
}

void FrameTemplate::finish(SyncMode mode) {
    if (finished_) return;
    // Offsets of locals in their slot arenas.
    uint64_t at[2] = {0, 0};
    for (Symbol& s : symbols_)
        if (s.kind == SymbolKind::Local) {
            uint64_t& a = at[s.memory == Memory::Readback ? 1 : 0];
            s.offset = a;
            a += s.bytes;
        }
    // Derive: one ResourceSync per symbol; a frame's locals are born in the frame and resident memory was published
    // before any frame, so each symbol's first use needs nothing, which is what a list's derivation assumes.
    std::vector<ResourceSync> res(symbols_.size());
    ListSync sync(mode == SyncMode::Oracle || mode == SyncMode::DropPassBarriers ? mode : SyncMode::Derived);
    std::vector<UseRec> recs;
    for (const Pass& p : passes_) {
        recs.clear();
        for (const TemplateUse& u : p.uses) {
            const Symbol& s = symbols_[u.symbol];
            const bool read = u.access == Access::Read || u.access == Access::ReadWrite;
            const bool write = u.access != Access::Read;
            if (write && s.kind == SymbolKind::Resident)
                throw std::invalid_argument(std::string("FrameTemplate ") + label_ + ": pass " + p.label +
                                            " writes resident memory " + s.label);
            if (write && s.kind == SymbolKind::Local && s.memory == Memory::Readback) hostRead_ = true;
            UseRec r{&res[u.symbol], u.stages, accessFor(u.stages, read, write), write, u.access == Access::Overwrite};
            auto it = std::find_if(recs.begin(), recs.end(), [&](const UseRec& x) { return x.res == r.res; });
            if (it == recs.end()) {
                recs.push_back(r);
            } else {
                it->stages |= r.stages, it->access |= r.access, it->write |= r.write;
            }
        }
        const Dep d = sync.pass(recs);
        barriers_.push_back({d.srcStages, d.srcAccess, d.dstStages, d.dstAccess});
    }
    finished_ = true;
}

FrameSlot::FrameSlot(Device& d, const FrameTemplate& t) : dev_(d), t_(t) {
    if (!t.finished()) throw std::logic_error("FrameSlot: the template is not finished");
    const uint64_t sb = t.localBytes(Memory::Scratch), rb = t.localBytes(Memory::Readback);
    if (sb && !(scratch_ = dev_.createArena({sb, Memory::Scratch, "frame.scratch"})))
        throw std::runtime_error("FrameSlot: scratch arena");
    if (rb && !(readback_ = dev_.createArena({rb, Memory::Readback, "frame.readback"})))
        throw std::runtime_error("FrameSlot: readback arena");
    textures_.assign(t.symbols().size(), nullptr);
    for (size_t i = 0; i < t.symbols().size(); ++i)
        if (t.symbols()[i].kind == FrameTemplate::SymbolKind::LocalTexture &&
            !(textures_[i] = dev_.createTexture(t.symbols()[i].texture)))
            throw std::runtime_error("FrameSlot: texture");
}

FrameSlot::~FrameSlot() {
    for (Texture* x : textures_)
        if (x) dev_.destroy(x);
    if (scratch_) dev_.destroy(scratch_);
    if (readback_) dev_.destroy(readback_);
}

void FrameSlot::acquire() {
    if (last_) dev_.settle(last_);
}

Arena* FrameSlot::arena(Memory m) const { return m == Memory::Readback ? readback_ : scratch_; }
Texture* FrameSlot::texture(uint32_t symbol) const { return textures_[symbol]; }

const uint8_t* FrameSlot::readback(uint32_t symbol) const {
    const FrameTemplate::Symbol& s = t_.symbols()[symbol];
    if (s.kind != FrameTemplate::SymbolKind::Local || s.memory != Memory::Readback) return nullptr;
    return readback_->cpu + s.offset;
}

FramePack::FramePack(CommandList& l, const FrameTemplate& t, std::span<FrameSlot* const> frames)
    : list_(l), t_(t), frames_(frames.begin(), frames.end()) {
    if (!t.finished()) throw std::logic_error("FramePack: the template is not finished");
}

void FramePack::phase(uint32_t pass) {
    auto& L = static_cast<ListBase&>(list_);
    if (!started_) {
        started_ = true;
        if (serialize) L.stampBarrier({kUseAllStages, kAccAll & ~kAccHostRead, kUseAllStages, kAccAll & ~kAccHostRead});
    }
    if (pass == phase_) return;
    if (phase_ != ~0u && pass != phase_ + 1) throw std::logic_error("FramePack: passes out of template order");
    if (phase_ == ~0u && pass != 0) throw std::logic_error("FramePack: the first pass is pass 0");
    phase_ = pass;
    const FrameTemplate::Barrier& b = t_.barriers()[pass];
    if (b.srcStages) L.stampBarrier({b.srcStages, b.srcAccess, b.dstStages, b.dstAccess});
}

uint64_t FramePack::address(uint32_t pass, uint32_t frame, uint32_t use) const {
    const FrameTemplate::Pass& p = t_.passes()[pass];
    const TemplateUse& u = p.uses[use];
    const FrameTemplate::Symbol& s = t_.symbols()[u.symbol];
    const FrameSlot& f = *frames_[frame];
    switch (s.kind) {
        case FrameTemplate::SymbolKind::Local: {
            const Arena* a = f.arena(s.memory);
            return a->gpu + s.offset;
        }
        case FrameTemplate::SymbolKind::LocalTexture: {
            const Texture* x = f.texture(u.symbol);
            return u.access == Access::Read ? x->sampled : x->storage;
        }
        case FrameTemplate::SymbolKind::Resident: return s.region->arena->gpu + s.region->offset;
    }
    return 0;
}

ComputePass* FramePack::compute(uint32_t pass, uint32_t frame) {
    if (t_.passes()[pass].kind != FrameTemplate::PassKind::Compute) throw std::logic_error("FramePack: not a compute pass");
    phase(pass);
    ComputePass* c = static_cast<ListBase&>(list_).beginComputeStamped(t_.passes()[pass].label);
    if (!c) return nullptr;
    c->addresses.clear();
    for (uint32_t u = 0; u < t_.passes()[pass].uses.size(); ++u) c->addresses.push_back(address(pass, frame, u));
    return c;
}

void FramePack::copy(uint32_t pass, uint32_t frame) {
    const FrameTemplate::Pass& p = t_.passes()[pass];
    phase(pass);
    auto& L = static_cast<ListBase&>(list_);
    const FrameSlot& f = *frames_[frame];
    const FrameTemplate::Symbol& dst = t_.symbols()[p.uses[1].symbol];
    if (p.kind == FrameTemplate::PassKind::CopyTexture) {
        L.copyStamped(f.texture(p.uses[0].symbol), f.arena(dst.memory), dst.offset, p.bytesPerRow);
    } else if (p.kind == FrameTemplate::PassKind::CopyBuffer) {
        const FrameTemplate::Symbol& src = t_.symbols()[p.uses[0].symbol];
        Arena* sa = src.kind == FrameTemplate::SymbolKind::Resident ? src.region->arena : f.arena(src.memory);
        const uint64_t so = src.kind == FrameTemplate::SymbolKind::Resident ? src.region->offset : src.offset;
        L.copyStamped(sa, so, f.arena(dst.memory), dst.offset, p.bytes);
    } else {
        throw std::logic_error("FramePack: not a copy pass");
    }
}

void FramePack::upload(uint32_t pass, uint32_t frame, const StreamAlloc& src, uint64_t bytes) {
    const FrameTemplate::Pass& p = t_.passes()[pass];
    if (p.kind != FrameTemplate::PassKind::Upload) throw std::logic_error("FramePack: not an upload pass");
    phase(pass);
    const FrameSlot& f = *frames_[frame];
    const FrameTemplate::Symbol& dst = t_.symbols()[p.uses[0].symbol];
    if (bytes > dst.bytes) throw std::length_error("FramePack: an upload larger than its local");
    if (bytes) static_cast<ListBase&>(list_).copyStamped(src.arena, src.offset, f.arena(dst.memory), dst.offset, bytes);
}

void FramePack::end() {
    if (t_.hostRead()) static_cast<ListBase&>(list_).hostBarrier();
}

void FramePack::submitted(SubmitSerial s) {
    for (FrameSlot* f : frames_) f->used(s);
}

}  // namespace palladion::gpu
