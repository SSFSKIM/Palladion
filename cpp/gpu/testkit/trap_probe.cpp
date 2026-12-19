// The trap reporter's probe (pld_gpu_trap_report_test, trap_report_test.sh): links the testkit, whose reporter arms
// itself from PALLADION_GPU_TRAP_REPORT before main, and dies by a trap instruction in a function of its own name. No GPU.
#include "palladion/gpu/testkit.h"

#include <cstdio>

extern "C" [[gnu::noinline]] void pld_trap_probe_trap() { __builtin_trap(); }

int main() {
    (void)palladion::gpu::testkit::executor();  // the testkit's object, and so its reporter, linked in
    std::printf("trap probe: trapping\n");
    std::fflush(stdout);
    pld_trap_probe_trap();
    return 0;
}
