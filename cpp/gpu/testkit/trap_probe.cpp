// The trap reporter's probe (pld_gpu_trap_report_test, trap_report_test.sh): links the testkit, whose reporter arms
// itself from PALLADION_GPU_TRAP_REPORT before main, allocates a block and frees it, and dies by a trap instruction in
// a function of its own name with the block's address in its first argument register (so, under
// MallocStackLoggingNoCompact=1 and PALLADION_GPU_TRAP_HISTORY=1 on macOS, malloc_history names the block's allocation
// and free). No GPU.
#include "palladion/gpu/testkit.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" [[gnu::noinline]] void* pld_trap_probe_alloc() { return std::malloc(48); }
extern "C" [[gnu::noinline]] void pld_trap_probe_trap(uintptr_t block) {
    asm volatile("" ::"r"(block));
    __builtin_trap();
}

// `pld-gpu-trap-probe heap` (by hand, macOS): instead, frees blocks, writes into them, and allocates until the
// allocator's own freelist check traps, as the gpu-indexed job's Metal trap did; the report shows which register holds
// which block.
[[gnu::noinline]] int heapTrap() {
    void* volatile kept = nullptr;  // so the compiler keeps the allocations it would otherwise drop as unused
    for (int round = 0; round < 256; ++round) {
        void* blocks[256];
        for (auto& b : blocks) b = std::malloc(256);
        uintptr_t freed[32];
        for (int i = 0; i < 32; ++i) {
            freed[i] = reinterpret_cast<uintptr_t>(blocks[64 + 2 * i]);
            std::free(blocks[64 + 2 * i]);
        }
        std::printf("trap probe: round %d freed 32 blocks of 256 bytes, 0x%llx..0x%llx, writing into them\n", round,
                    (unsigned long long)freed[0], (unsigned long long)freed[31]);
        std::fflush(stdout);
        for (uintptr_t at : freed) std::memset(reinterpret_cast<void*>(at), 0x41, 64);  // the use after free
        for (int i = 0; i < 1 << 12; ++i) kept = std::malloc(256);
    }
    (void)kept;
    std::printf("trap probe: the allocator did not trap\n");
    return 1;
}

int main(int argc, char** argv) {
    (void)palladion::gpu::testkit::executor();  // the testkit's object, and so its reporter, linked in
    if (argc > 1 && std::strcmp(argv[1], "heap") == 0) return heapTrap();
    void* block = pld_trap_probe_alloc();
    std::printf("trap probe: block %p, trapping\n", block);
    std::fflush(stdout);
    const auto at = reinterpret_cast<uintptr_t>(block);
    std::free(block);
    pld_trap_probe_trap(at);
    return 0;
}
