# Scratch: figures of products a line an admission, and the arm that puts apart only what the driver requires apart. Never committed.
def ed(p,reps):
    s=open(p).read()
    for a,b in reps:
        assert s.count(a)==1,(p,s.count(a),a[:120]); s=s.replace(a,b)
    open(p,'w').write(s)
ed('cpp/gpu/vulkan/device_vk.cpp',[("    const bool wantsOwn = alone.requiresDedicatedAllocation || alone.prefersDedicatedAllocation;\n    return known","    const char* const pool = std::getenv(\"PALLADION_GPU_POOL_PRODUCTS\");  // 'r': apart only what is required apart\n    const bool wantsOwn = alone.requiresDedicatedAllocation || (alone.prefersDedicatedAllocation && !(pool && *pool == 'r'));\n    return known")])
ed('cpp/gpu/src/core.cpp',[
("Admission DeviceImpl::admit(Budget& budget, const Reservation& r) {\n",'''static std::atomic<uint64_t> gProductMissed{0}, gProductCleared{0}, gProductPlaced{0}, gProductFound{0}, gProductAsked{0};
Admission DeviceImpl::admit(Budget& budget, const Reservation& r) {
    static std::FILE* const figures = std::getenv("PALLADION_PRODUCT_FIGURES") ? std::fopen(std::getenv("PALLADION_PRODUCT_FIGURES"), "a") : nullptr;
    if (figures) {
        const ProductMemoryStats m = productMemory(*derived_);
        const auto n = [](MemKind k, const std::atomic<uint64_t> (&of)[kMemKinds]) { return (unsigned long long)of[size_t(k)].load(); };
        std::fprintf(figures, "%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu\\n", (unsigned long long)nowNs(), n(MemKind::Product, inst.backendAllocs),
                     n(MemKind::ProductTextures, inst.backendAllocs), n(MemKind::Product, inst.backendFrees), n(MemKind::ProductTextures, inst.backendFrees),
                     (unsigned long long)m.held, (unsigned long long)m.kept, (unsigned long long)m.charged, (unsigned long long)m.past, (unsigned long long)derived_->limit(),
                     (unsigned long long)gProductMissed.load(), (unsigned long long)gProductCleared.load(), (unsigned long long)gProductPlaced.load(), (unsigned long long)gProductFound.load(),
                     (unsigned long long)m.gapBytes, (unsigned long long)gProductAsked.load(), [&] { unsigned long long a = 0; for (size_t k = 0; k < kMemKinds; ++k) a += inst.backendAllocs[k].load(); return a; }());
        std::fflush(figures);
    }
'''),
("        if (!backend_->textureClear(v[i].texture)) continue;\n","        if (!backend_->textureClear(v[i].texture)) { ++gProductMissed; continue; }\n        ++gProductCleared;\n"),
("        if (!x.texture || x.image || x.apart) continue;\n        x.image = backend_->placeTexture","        if (x.texture && x.image) ++gProductFound;\n        if (!x.texture || x.image || x.apart) continue;\n        ++gProductPlaced;\n        x.image = backend_->placeTexture"),
("    placing.ahead = true;\n","    placing.ahead = true;\n    --gProductAsked;\n") if False else ("// Reserved under the lock, made with no lock held, published under it (the threading model); nothing sees the product\n// before it is returned.\n","// Reserved under the lock, made with no lock held, published under it (the threading model); nothing sees the product\n// before it is returned.\n"),
("    ProductCall call{this, placing};\n    AtCommit at;\n    const auto publishes","    gProductAsked += comps.size();\n    ProductCall call{this, placing};\n    AtCommit at;\n    const auto publishes"),
])
s=open('cpp/gpu/src/core.cpp').read()
d="static std::atomic<uint64_t> gProductMissed{0}, gProductCleared{0}, gProductPlaced{0}, gProductFound{0}, gProductAsked{0};\n"
s=s.replace(d,""); i=s.index("class KeptMemory {"); s=s[:i]+d+s[i:]
open('cpp/gpu/src/core.cpp','w').write(s)
