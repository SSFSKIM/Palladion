// A small builder for pass graphs in tests: slots, then passes with their uses, cut into lists and segments.
#pragma once

#include "palladion/gpu/pass_graph.h"

#include <initializer_list>
#include <vector>

namespace palladion::gpu::testing {

struct U {
    uint32_t slot;
    Access access;
    uint32_t stages;
};

class Builder {
public:
    // Slots. Each returns the slot's index.
    uint32_t scratch(uint64_t bytes = 256, uint32_t key = ~0u) { return frame(Memory::Scratch, bytes, key); }
    uint32_t stream(uint64_t bytes = 256, uint32_t key = ~0u) { return frame(Memory::Stream, bytes, key); }
    // What the layer writes while the pass that reads it is recorded (SlotDecl::recorded).
    uint32_t recorded(uint64_t bytes) {
        const uint32_t s = stream(bytes);
        slot(s).recorded = true;
        return s;
    }
    uint32_t readback(uint64_t bytes = 256, uint32_t key = ~0u) { return frame(Memory::Readback, bytes, key); }
    uint32_t frame(Memory m, uint64_t bytes, uint32_t key) {
        SlotDecl s;
        s.memory = m, s.bytes = bytes, s.key = key == ~0u ? nextKey_++ : key;
        return add(s);
    }
    uint32_t texture(uint32_t usage = kTexColorTarget | kTexSampled | kTexStorage, Format f = Format::RGBA8Unorm,
                     uint32_t w = 16, uint32_t h = 16, uint32_t key = ~0u) {
        SlotDecl s;
        s.kind = SlotKind::Texture;
        s.texture.format = f, s.texture.width = w, s.texture.height = h, s.texture.usage = usage;
        s.key = key == ~0u ? nextKey_++ : key;
        return add(s);
    }
    uint32_t product(bool produced, uint64_t bytes = 256) {
        SlotDecl s;
        s.own = Ownership::SharedDerived, s.produced = produced, s.bytes = bytes;
        return add(s);
    }
    uint32_t surface(Format f = Format::R8Unorm, uint32_t w = 16, uint32_t h = 16) {
        SlotDecl s;
        s.own = Ownership::EncoderSurface, s.kind = SlotKind::Texture;
        s.texture.format = f, s.texture.width = w, s.texture.height = h, s.texture.usage = kTexStorage | kTexColorTarget;
        return add(s);
    }
    uint32_t structure(uint64_t bytes = 256, uint32_t key = ~0u) {
        SlotDecl s;
        s.kind = SlotKind::Structure, s.bytes = bytes, s.key = key == ~0u ? nextKey_++ : key;
        return add(s);
    }
    uint32_t structureProduct(bool produced, uint64_t bytes = 256) {
        const uint32_t s = product(produced, bytes);
        slot(s).kind = SlotKind::Structure;
        return s;
    }
    uint32_t add(const SlotDecl& s) {
        g.slots.push_back(s);
        return uint32_t(g.slots.size() - 1);
    }
    SlotDecl& slot(uint32_t i) { return g.slots[i]; }

    // Passes, in execution order. Each returns the pass's index.
    uint32_t pass(PassKind k, std::initializer_list<U> uses, uint32_t flags = 0) { return pass(k, std::vector<U>(uses), flags); }
    uint32_t pass(PassKind k, const std::vector<U>& uses, uint32_t flags = 0) {
        PassDecl p;
        p.kind = k, p.firstUse = uint32_t(g.uses.size()), p.useCount = uint32_t(uses.size()), p.flags = flags;
        for (const U& u : uses) g.uses.push_back({u.slot, u.access, u.stages});
        g.passes.push_back(p);
        return uint32_t(g.passes.size() - 1);
    }
    uint32_t compute(std::initializer_list<U> uses, uint32_t flags = 0) { return pass(PassKind::Compute, uses, flags); }
    uint32_t render(std::initializer_list<U> uses, uint32_t flags = 0) { return pass(PassKind::Render, uses, flags); }
    uint32_t build(std::initializer_list<U> uses, uint32_t flags = 0) { return pass(PassKind::BuildStructures, uses, flags); }
    uint32_t copy(uint32_t from, uint32_t to) {
        return pass(PassKind::Copy, {{from, Access::Read, kStageCopy}, {to, Access::Write, kStageCopy}});
    }
    uint32_t fill(uint32_t to) { return pass(PassKind::Fill, {{to, Access::Write, kStageCopy}}); }
    uint32_t handOff(std::initializer_list<uint32_t> surfaces) {
        PassDecl p;
        p.kind = PassKind::HandOff, p.firstUse = uint32_t(g.uses.size()), p.useCount = uint32_t(surfaces.size());
        for (uint32_t s : surfaces) g.uses.push_back({s, Access::Read, 0});
        g.passes.push_back(p);
        return uint32_t(g.passes.size() - 1);
    }
    uint32_t timestamp() { return pass(PassKind::Timestamp, {}); }

    // Cuts: list boundaries before the given passes, segment boundaries before the given lists. Without a call, one
    // list and one segment.
    Builder& lists(std::initializer_list<uint32_t> starts) {
        listStarts_.assign(starts);
        return *this;
    }
    Builder& lists(const std::vector<uint32_t>& starts) {
        listStarts_ = starts;
        return *this;
    }
    Builder& segments(std::initializer_list<uint32_t> starts) {
        segStarts_.assign(starts);
        return *this;
    }

    PassGraph build() const {
        PassGraph out = g;
        std::vector<uint32_t> ls{0};
        for (uint32_t s : listStarts_)
            if (s > 0) ls.push_back(s);
        for (size_t i = 0; i < ls.size(); ++i) {
            const uint32_t end = i + 1 < ls.size() ? ls[i + 1] : uint32_t(out.passes.size());
            if (end > ls[i]) out.lists.push_back({ls[i], end - ls[i]});
        }
        std::vector<uint32_t> ss{0};
        for (uint32_t s : segStarts_)
            if (s > 0) ss.push_back(s);
        for (size_t i = 0; i < ss.size(); ++i) {
            const uint32_t end = i + 1 < ss.size() ? ss[i + 1] : uint32_t(out.lists.size());
            if (end > ss[i]) out.segments.push_back({ss[i], end - ss[i]});
        }
        out.pieces = out.segments.size() > 1;  // a test cuts segments to submit them apart; one that does not says so
        return out;
    }

    PassGraph g;

private:
    uint32_t nextKey_ = 1;
    std::vector<uint32_t> listStarts_, segStarts_;
};

constexpr Access R = Access::Read, W = Access::Write, RW = Access::ReadWrite;

}  // namespace palladion::gpu::testing
