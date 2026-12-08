// Under the Metal debug layer (MTL_DEBUG_LAYER=1) each pass binds through an argument table of its own, so a pass sees
// none of the bindings an earlier pass set: a slot its functions read and it never set is reported by the layer, which
// aborts in assert mode. Outside the layer passes share one table per device, as before (nothing to pay in release).
//
// The scenario, in a child process (Metal reads its debug switches when the process starts): pass 1 runs csCopy, which
// reads group 1 and leaves it bound; pass 2 runs csStale, whose Metal code reads group 1 too but whose entry point
// records group 0 alone (a module made by hand: the toolchain would record group 1 and refuse a pipeline without it),
// so the RHI lets the pass set group 0 alone. Without the layer csStale reads pass 1's binding; under it the process
// aborts on the slot never set. With one table per device the layer saw pass 1's binding and said nothing. Both passes
// are in one recording, so a table per recording would be caught too. The child prints a line once pass 1 has ended
// and another just before pass 2's dispatch, so the abort is known to be that one.
//
// Under the layer a pass whose fresh table cannot be made is refused, with an error, rather than run on the shared
// table (a test hook makes the allocation fail).
#include "palladion/rhi/rhi.h"
#include "../../src/metal/test_hooks.h"

#include <gtest/gtest.h>
#include <mach-o/dyld.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

extern char** environ;

namespace {

using namespace palladion::rhi;

constexpr char kMsl[] = R"(#include <metal_stdlib>
using namespace metal;
struct Out { device uint* p; };
struct In { device uint* p; };
kernel void csCopy(constant Out& o [[buffer(0)]], constant In& i [[buffer(1)]]) { o.p[0] = i.p[0] + 1u; }
kernel void csStale(constant Out& o [[buffer(0)]], constant In& i [[buffer(1)]]) { o.p[1] = i.p[0] + 2u; }
)";

// The child's scenario: "stale" or "refused"; empty in the parent.
std::string childMode() {
    const char* c = std::getenv("PLD_DEBUG_TABLES_CHILD");
    return c ? c : "";
}

// The stale-binding scenario; prints "values a b" and returns 0 when every call succeeded.
int scenario() {
    DeviceOptions o;
    o.validation = false;  // the debug layer comes from the environment; shader validation stays off
    std::unique_ptr<Device> d = createDevice(Backend::Metal, o);
    if (!d) return 2;
    const BindGroupLayoutEntry le[] = {{0, kStageCompute, BindingType::StorageBuffer}};
    BindGroupLayout* l = d->createBindGroupLayout({le, "buffer"});
    const ShaderBindingUse both[] = {{0, 0, BindingType::StorageBuffer}, {1, 0, BindingType::StorageBufferReadOnly}};
    const ShaderBindingUse outOnly[] = {{0, 0, BindingType::StorageBuffer}};
    const ShaderEntryPoint entries[] = {{"csCopy", kStageCompute, {1, 1, 1}, both},
                                        {"csStale", kStageCompute, {1, 1, 1}, outOnly}};
    ShaderModuleDesc md;
    md.code = std::span(reinterpret_cast<const uint8_t*>(kMsl), sizeof kMsl - 1);
    md.entryPoints = entries;
    md.label = "tables";
    ShaderModule* m = d->createShaderModule(md);
    BindGroupLayout* two[] = {l, l};
    ComputePipelineDesc cd;
    cd.compute = {m, "csCopy"};
    cd.bindGroupLayouts = two;
    cd.label = "copy";
    ComputePipeline* copy = d->createComputePipeline(cd);
    cd.compute = {m, "csStale"};
    cd.bindGroupLayouts = std::span<BindGroupLayout* const>(two, 1);
    cd.label = "stale";
    ComputePipeline* stale = d->createComputePipeline(cd);
    Buffer* in = d->createBuffer({16, kBufStorage | kBufCopyDst, "in"});
    Buffer* out = d->createBuffer({16, kBufStorage | kBufCopySrc, "out"});
    Buffer* read = d->createBuffer({16, kBufReadback | kBufCopyDst, "read"});
    if (!l || !m || !copy || !stale || !in || !out || !read) return 3;
    const uint32_t forty[4] = {40, 0, 0, 0};
    d->writeBuffer(in, 0, forty, sizeof forty);
    BindGroupEntry eo, ei;
    eo.binding = ei.binding = 0;
    eo.buffer = out;
    ei.buffer = in;
    BindGroup* gOut = d->createBindGroup({l, std::span(&eo, 1), "out"});
    BindGroup* gIn = d->createBindGroup({l, std::span(&ei, 1), "in"});

    CommandEncoder* enc = d->beginCommands();
    BindGroup* pair[] = {gOut, gIn};
    ComputePass* c = enc->beginComputePass({pair, "sets group 1"});
    c->setPipeline(copy);
    c->setBindGroup(0, gOut);
    c->setBindGroup(1, gIn);
    c->dispatch(1);
    c->end();
    std::printf("pass 1 ended\n");
    std::fflush(stdout);
    // In the same recording: a table per recording rather than per pass would hand pass 2 pass 1's binding.
    c = enc->beginComputePass({std::span<BindGroup* const>(pair, 1), "leaves group 1 unset"});
    c->setPipeline(stale);
    c->setBindGroup(0, gOut);
    std::printf("pass 2 dispatches\n");
    std::fflush(stdout);
    c->dispatch(1);
    c->end();
    enc->copyBufferToBuffer(out, 0, read, 0, 16);
    d->wait(d->submit(enc));
    const auto* v = static_cast<const uint32_t*>(d->mapRead(read));
    std::printf("values %u %u\n", v[0], v[1]);
    std::fflush(stdout);
    for (BindGroup* g : pair) d->destroy(g);
    d->destroy(read);
    d->destroy(out);
    d->destroy(in);
    d->destroy(stale);
    d->destroy(copy);
    d->destroy(m);
    d->destroy(l);
    return d->errorCount() == 0 ? 0 : 4;
}

// Under the debug layer: the first pass's table fails to allocate, so the pass is refused with one error; the next
// pass gets its table. Prints "refused" and returns 0 when that is what happened.
int refusal() {
    std::vector<std::string> messages;
    DeviceOptions o;
    o.validation = false;
    o.onError = [&](const char* m) { messages.emplace_back(m); };
    std::unique_ptr<Device> d = createDevice(Backend::Metal, o);
    if (!d) return 2;
    metal::test::failArgumentTables(*d, 1);
    CommandEncoder* enc = d->beginCommands();
    const bool refused = enc->beginComputePass({{}, "no table"}) == nullptr;
    ComputePass* next = enc->beginComputePass({{}, "with its table"});
    if (next) next->end();
    d->wait(d->submit(enc));
    for (const std::string& m : messages) std::printf("error: %s\n", m.c_str());
    std::fflush(stdout);
    if (!refused || !next || d->errorCount() != 1 || messages.size() != 1 ||
        messages[0].find("pass 'no table': no argument table of its own under the debug layer") == std::string::npos)
        return 5;
    std::printf("refused\n");
    std::fflush(stdout);  // the child leaves by _Exit
    return 0;
}

// Runs scenario `mode` in a child process with `env` in place of the caller's Metal switches; its output, and its wait
// status in `status`.
std::string runChild(const std::string& mode, std::vector<std::string> env, int& status) {
    char path[4096];
    uint32_t size = sizeof path;
    status = -1;
    if (_NSGetExecutablePath(path, &size) != 0) return "no executable path";
    env.emplace_back("PLD_DEBUG_TABLES_CHILD=" + mode);
    for (char** e = environ; *e; ++e) {
        const std::string_view v = *e;
        if (!v.starts_with("MTL_") && !v.starts_with("GTEST_") && !v.starts_with("PLD_DEBUG_TABLES_CHILD="))
            env.emplace_back(v);
    }
    std::vector<char*> envp;
    for (std::string& e : env) envp.push_back(e.data());
    envp.push_back(nullptr);
    std::string filter = "--gtest_filter=DebugTables.Scenario";
    char* argv[] = {path, filter.data(), nullptr};
    int out[2];
    if (pipe(out) != 0) return "no pipe";
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, out[1], STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions, out[1], STDERR_FILENO);
    posix_spawn_file_actions_addclose(&actions, out[0]);
    pid_t pid = 0;
    const int spawned = posix_spawn(&pid, path, &actions, nullptr, argv, envp.data());
    posix_spawn_file_actions_destroy(&actions);
    close(out[1]);
    std::string output;
    if (spawned == 0) {
        char buf[4096];
        for (ssize_t n; (n = read(out[0], buf, sizeof buf)) > 0;) output.append(buf, size_t(n));
        waitpid(pid, &status, 0);
    } else {
        output = std::string("posix_spawn: ") + std::strerror(spawned);
    }
    close(out[0]);
    return output;
}

// The child's body: skipped in the parent.
TEST(DebugTables, Scenario) {
    const std::string mode = childMode();
    if (mode.empty()) GTEST_SKIP() << "run by the cases below in a child process";
    std::_Exit(mode == "refused" ? refusal() : scenario());
}

bool haveMetal() {
    DeviceOptions o;
    o.validation = false;
    return createDevice(Backend::Metal, o) != nullptr;
}

TEST(DebugTables, APassSeesNoBindingAnEarlierPassSet) {
    if (!childMode().empty()) GTEST_SKIP();
    {
        DeviceOptions o;
        o.validation = false;
        if (!createDevice(Backend::Metal, o)) {
            const char* r = std::getenv("PALLADION_REQUIRE_GPU");
            if (r && std::strcmp(r, "1") == 0) FAIL() << "no Metal device";
            GTEST_SKIP() << "no Metal device here";
        }
    }
    // Outside the layer the pass runs on pass 1's binding: csStale reads 40 through group 1 and writes 42.
    int status = 0;
    std::string output = runChild("stale", {}, status);
    ASSERT_TRUE(WIFEXITED(status) && WEXITSTATUS(status) == 0) << output;
    EXPECT_NE(output.find("values 41 42"), std::string::npos) << output;
    // Under the layer, in assert mode, the slot csStale reads and its pass never set aborts the process at pass 2's
    // dispatch, after pass 1 ended.
    output = runChild("stale", {"MTL_DEBUG_LAYER=1", "MTL_DEBUG_LAYER_ERROR_MODE=assert"}, status);
    EXPECT_TRUE(WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT) << "status " << status << ":\n" << output;
    const size_t ran = output.find("pass 1 ended"), dispatches = output.find("pass 2 dispatches"),
                 report = output.find("Compute Function(csStale): Buffer binding at index 1 ");
    EXPECT_TRUE(ran != std::string::npos && dispatches != std::string::npos && report != std::string::npos &&
                ran < dispatches && dispatches < report)
        << output;
    EXPECT_NE(output.find("was never set"), std::string::npos) << output;
    EXPECT_EQ(output.find("values"), std::string::npos) << output;
}

TEST(DebugTables, APassWithoutATableOfItsOwnIsRefused) {
    if (!childMode().empty()) GTEST_SKIP();
    if (!haveMetal()) {
        const char* r = std::getenv("PALLADION_REQUIRE_GPU");
        if (r && std::strcmp(r, "1") == 0) FAIL() << "no Metal device";
        GTEST_SKIP() << "no Metal device here";
    }
    int status = 0;
    const std::string output = runChild("refused", {"MTL_DEBUG_LAYER=1", "MTL_DEBUG_LAYER_ERROR_MODE=assert"}, status);
    EXPECT_TRUE(WIFEXITED(status) && WEXITSTATUS(status) == 0) << "status " << status << ":\n" << output;
    EXPECT_NE(output.find("refused"), std::string::npos) << output;
}

}  // namespace
