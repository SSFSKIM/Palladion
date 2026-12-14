// The battery's flows on the CPU (tests/CMakeLists.txt, pld_gpu_battery_flow): the process runs on a trace executor
// whatever its environment says, so it never opens a GPU (testkit::open gives a trace device for trace-apple and
// trace-vulkan only).
#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

int main(int argc, char** argv) {
    const char* e = std::getenv("PALLADION_GPU_EXECUTOR");
    if (!e || std::strncmp(e, "trace-", 6) != 0) setenv("PALLADION_GPU_EXECUTOR", "trace-vulkan", 1);
    std::printf("[flow] executor %s: no GPU is opened\n", std::getenv("PALLADION_GPU_EXECUTOR"));
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
