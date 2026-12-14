// mtl4_reused_command_buffer_heap.mm: Metal's GPU validation layer faults at a Metal 4 queue commit when a command
// buffer that once recorded a use of a placement heap's texture is reused after that heap and texture were released.
//
// One file, Metal and Foundation only. Build and run (macOS 26 or later, an Apple GPU that supports Metal 4):
//
//   clang++ -std=c++17 -fobjc-arc -O1 mtl4_reused_command_buffer_heap.mm -framework Metal -framework Foundation \
//       -o mtl4_reused_command_buffer_heap
//   ./mtl4_reused_command_buffer_heap [directory for crash reports] [case letters, e.g. KAM; all when absent]
//
// Run with no case argument, the program is a driver. It runs each case below in a process of its own (itself, with
// `--case X`), with the environment that case names and nothing else from the MTL_* or NSZombie* variables of the
// caller. It prints each child's flushed lines, then one verdict per case:
//   right   the child printed "right" and exited 0;
//   fault   the child died on a signal, or exited non-zero other than with the codes below;
//   hang    the child's own watchdog fired (exit 3), or the child outlived its bound and the driver killed it by pid;
//   no-run  the child could not run (exit 2: no Metal 4 device, or an object could not be made).
// When a child faults, the driver copies the crash report for that pid (the newest .ips file under
// ~/Library/Logs/DiagnosticReports naming that pid) into the directory given, as case-<X>-<pid>.ips, without
// printing it. It exits 1 if any case faulted or hung, 2 if one could not run and none faulted, and 0 if all read right.
//
// The sequence. Every case starts the same way: one MTL4CommandQueue with one MTLResidencySet attached
// (addResidencySet:), a shared buffer in the set, one MTL4CommandAllocator, and then, in each of 16 cycles:
//   1. a new placement heap (MTLHeapTypePlacement, private storage, untracked), added to the set and the set committed;
//   2. a 1024 x 1024 RGBA16Float render-target texture placed in it at offset 0 (newTextureWithDescriptor:offset:);
//      the texture itself is not added to the set (the heap's entry makes it resident);
//   3. a command buffer whose render pass clears and stores that texture ("use"), committed, and waited to its end
//      through a shared event the queue signals after it; the allocator is reset after each wait;
//   4. the heap removed from the set (removeAllocation:), and then, in the case's order, the set committed, the texture
//      and the heap released (the program's last strong references dropped), and further command buffers ("next")
//      committed and each waited to its end. No "next" command buffer names the heap or the texture: each fills the
//      shared buffer from a compute encoder.
// Orders after step 4's removal:
//   A  commit the set; release; next 1; next 2.
//   B  release; commit the set; next 1; next 2.
//   C  commit the set; next 1; release; next 2; next 3.
//   K  (control) nothing removed or released in the cycle: next 1; next 2. Every heap lives to the end.
// Cases (order, command buffers, environment); GPU validation is MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1
// MTL_DEBUG_LAYER_ERROR_MODE=assert:
//   K  K, a new command buffer for every commit, GPU validation
//   A  A, a new command buffer for every commit, GPU validation
//   L  B, one command buffer object for every commit (begun again after each completion), GPU validation
//   M  A, one command buffer object for every commit, GPU validation
//   N  C, one command buffer object for every commit, GPU validation
//   O  B, one command buffer object for every commit, no Metal validation, NSZombieEnabled=YES
// After each release, the child prints whether the heap and the texture were deallocated, read from __weak
// references: "alive" means something other than this program still holds the object (the residency set holds a
// heap whose removal is staged until the set's commit).
//
// Why the sequences are legal:
//  * Reusing a command buffer: "You can reuse and repurpose each command buffer indefinitely by starting over,
//    encoding new commands, and committing it again, instead of allocating a new buffer." (Apple, "Understanding the
//    Metal 4 core API"). Each command buffer is begun again only after its previous commit has completed, and the
//    allocator is reset only after the command buffer using it has completed.
//  * Releasing the heap and texture: "each MTL4CommandBuffer instance doesn't create strong references to resources"
//    (the same page), so the program keeps them alive until the GPU work that uses them completes. The one command
//    buffer that names the texture ("use") has completed before any release, and no later commit names either object.
//  * Removal from the residency set is staged and applied at the set's commit: removeAllocation: "Marks an allocation
//    to be removed from the set on the next commit call"; commit "Commits any pending adds/removes" (MTLResidencySet.h).
//    In orders A and C the removal is committed before the release, so the set no longer contains the heap when it
//    is released. Order B releases while the removal is staged; the documentation does not say whether that is
//    allowed (it does not say whether a set retains its allocations), and this program observes that the set keeps
//    the heap alive until its commit. Cases M and N (orders A and C) fault without relying on order B.
//
// Each child has a watchdog of 60 s over its whole run; each waited command buffer has a 20 s bound. Both print a
// flushed "hang" line naming the step and exit 3.

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fstream>
#include <signal.h>
#include <spawn.h>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

extern char** environ;

namespace {

constexpr int kCycles = 16;
constexpr int kChildBoundSeconds = 60;
constexpr uint64_t kWaitMs = 20000;
constexpr int kDriverGraceSeconds = 15;
constexpr int kReportWaitSeconds = 30;

struct Case {
    const char* name;
    char order;
    std::vector<const char*> env;
    const char* what;
    bool reuse;
};

const std::vector<const char*> kGpuValidation = {"MTL_DEBUG_LAYER=1", "MTL_SHADER_VALIDATION=1",
                                                 "MTL_DEBUG_LAYER_ERROR_MODE=assert"};

std::vector<Case> cases() {
    return {
        {"K", 'K', kGpuValidation, "control: no removal and no release in the cycle (GPU validation)", false},
        {"A", 'A', kGpuValidation, "commit the set; release; next; next (GPU validation)", false},
        {"L", 'B', kGpuValidation, "order B, one command buffer object reused for every commit (GPU validation)", true},
        {"M", 'A', kGpuValidation, "order A, one command buffer object reused for every commit (GPU validation)", true},
        {"N", 'C', kGpuValidation, "order C, one command buffer object reused for every commit (GPU validation)", true},
        {"O", 'B', {"NSZombieEnabled=YES"}, "order B, one command buffer object reused (no Metal validation, zombies on)",
         true},
    };
}

std::atomic<const char*> gStep{"start"};
std::atomic<int> gCycle{-1};
const char* gCaseName = "?";

void say(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(stdout, fmt, ap);
    va_end(ap);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}

[[noreturn]] void hang(const char* why) {
    say("case %s: hang: %s, cycle %d, step '%s'", gCaseName, why, gCycle.load(), gStep.load());
    _exit(3);
}

[[noreturn]] void noRun(const char* what) {
    say("case %s: no-run: %s", gCaseName, what);
    _exit(2);
}

// ---- One case, in its own process ----------------------------------------------------------------------------------

int runCase(const Case& c) {
    gCaseName = c.name;
    std::thread([] {
        std::this_thread::sleep_for(std::chrono::seconds(kChildBoundSeconds));
        hang("the 60 s watchdog fired");
    }).detach();
    std::string seen;
    for (const char* k : {"MTL_DEBUG_LAYER", "MTL_SHADER_VALIDATION", "MTL_DEBUG_LAYER_ERROR_MODE", "NSZombieEnabled"}) {
        const char* v = std::getenv(k);
        seen += std::string(" ") + k + "=" + (v ? v : "(unset)");
    }
    @autoreleasepool {
        id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
        if (!dev) noRun("no Metal device");
        say("case %s: %s; device %s (%s), %s;%s", c.name, c.what, dev.name.UTF8String,
            NSStringFromClass([(id)dev class]).UTF8String,
            NSProcessInfo.processInfo.operatingSystemVersionString.UTF8String, seen.c_str());
        if (![dev supportsFamily:MTLGPUFamilyMetal4]) noRun("the device does not support MTLGPUFamilyMetal4");
        NSError* err = nil;
        id<MTL4CommandQueue> queue = [dev newMTL4CommandQueue];
        MTLResidencySetDescriptor* rd = [MTLResidencySetDescriptor new];
        rd.label = @"repro";
        id<MTLResidencySet> set = [dev newResidencySetWithDescriptor:rd error:&err];
        id<MTL4CommandAllocator> allocator = [dev newCommandAllocator];
        id<MTLSharedEvent> event = [dev newSharedEvent];
        id<MTLBuffer> scratch = [dev newBufferWithLength:1 << 20
                                                 options:MTLResourceStorageModeShared |
                                                         MTLResourceHazardTrackingModeUntracked];
        if (!queue || !set || !allocator || !event || !scratch)
            noRun("queue, residency set, allocator, event or buffer not made");
        [queue addResidencySet:set];
        [set addAllocation:scratch];
        [set commit];

        MTLTextureDescriptor* td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float
                                                                                      width:1024
                                                                                     height:1024
                                                                                  mipmapped:NO];
        td.storageMode = MTLStorageModePrivate;
        td.usage = MTLTextureUsageRenderTarget;
        const MTLSizeAndAlign sa = [dev heapTextureSizeAndAlignWithDescriptor:td];
        MTLHeapDescriptor* hd = [MTLHeapDescriptor new];
        hd.type = MTLHeapTypePlacement;
        hd.storageMode = MTLStorageModePrivate;
        hd.hazardTrackingMode = MTLHazardTrackingModeUntracked;
        hd.size = (sa.size + sa.align - 1) / sa.align * sa.align;

        uint64_t value = 0;
        NSMutableArray<NSString*>* gpuErrors = [NSMutableArray array];  // written by the feedback handler
        MTL4CommitOptions* options = [MTL4CommitOptions new];
        [options addFeedbackHandler:^(id<MTL4CommitFeedback> feedback) {
            if (!feedback.error) return;
            @synchronized(gpuErrors) {
                [gpuErrors addObject:feedback.error.localizedDescription];
            }
        }];
        id<MTL4CommandBuffer> reused = nil;  // the one command buffer object, when the case reuses one
        // One command buffer: a clear-and-store render pass of `target`, or a fill of the shared buffer when `target`
        // is nil; committed, then waited to its end through the event the queue signals after it.
        auto submit = [&](id<MTLTexture> target, const char* step) {
            @autoreleasepool {
                gStep = step;
                id<MTL4CommandBuffer> cb = nil;
                if (c.reuse) {
                    if (!reused) reused = [dev newCommandBuffer];
                    cb = reused;
                } else {
                    cb = [dev newCommandBuffer];
                }
                [cb beginCommandBufferWithAllocator:allocator];
                if (target) {
                    MTL4RenderPassDescriptor* rp = [MTL4RenderPassDescriptor new];
                    rp.colorAttachments[0].texture = target;
                    rp.colorAttachments[0].loadAction = MTLLoadActionClear;
                    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
                    rp.colorAttachments[0].clearColor = MTLClearColorMake(0.25, 0.5, 0.75, 1.0);
                    id<MTL4RenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
                    [e endEncoding];
                } else {
                    id<MTL4ComputeCommandEncoder> e = [cb computeCommandEncoder];
                    [e fillBuffer:scratch range:NSMakeRange(0, 4096) value:0x5a];
                    [e endEncoding];
                }
                [cb endCommandBuffer];
                say("case %s: cycle %d: %s: queue commit", c.name, gCycle.load(), step);
                id<MTL4CommandBuffer> cbs[1] = {cb};
                [queue commit:cbs count:1 options:options];
                [queue signalEvent:event value:++value];
                if (![event waitUntilSignaledValue:value timeoutMS:kWaitMs]) hang("a command buffer did not end in 20 s");
                [allocator reset];
                NSString* gpuError = nil;
                @synchronized(gpuErrors) {
                    gpuError = gpuErrors.firstObject;
                }
                if (gpuError) {
                    say("case %s: fault: command buffer error at step '%s': %s", c.name, step, gpuError.UTF8String);
                    _exit(4);
                }
            }
        };
        auto commitSet = [&](const char* step) {
            gStep = step;
            say("case %s: cycle %d: %s: residency set commit", c.name, gCycle.load(), step);
            [set commit];
        };

        NSMutableArray* kept = [NSMutableArray array];
        for (int i = 0; i < kCycles; ++i) {
            gCycle = i;
            id<MTLHeap> heap;
            id<MTLTexture> tex;
            @autoreleasepool {
                heap = [dev newHeapWithDescriptor:hd];
                if (!heap) noRun("heap not made");
                [set addAllocation:heap];
                [set commit];
                tex = [heap newTextureWithDescriptor:td offset:0];
                if (!tex) noRun("texture not placed");
            }
            submit(tex, "use");  // the only command buffer that names the texture; it has ended when this returns
            __weak id<MTLHeap> weakHeap = heap;
            __weak id<MTLTexture> weakTex = tex;
            auto release = [&](const char* step) {
                gStep = step;
                @autoreleasepool {
                    tex = nil;
                    heap = nil;
                }
                id<MTLTexture> t = weakTex;
                id<MTLHeap> h = weakHeap;
                say("case %s: cycle %d: %s: released; texture %s, heap %s", c.name, i, step,
                    t ? "alive" : "deallocated", h ? "alive" : "deallocated");
            };
            auto probe = [&](const char* step) {
                id<MTLTexture> t = weakTex;
                id<MTLHeap> h = weakHeap;
                say("case %s: cycle %d: %s: texture %s, heap %s", c.name, i, step, t ? "alive" : "deallocated",
                    h ? "alive" : "deallocated");
            };
            if (c.order == 'K') {
                [kept addObject:heap];
                [kept addObject:tex];
                tex = nil, heap = nil;
                submit(nil, "next 1");
                submit(nil, "next 2");
                continue;
            }
            gStep = "remove";
            [set removeAllocation:heap];
            switch (c.order) {
                case 'A':
                    commitSet("removal's commit");
                    release("release");
                    submit(nil, "next 1");
                    submit(nil, "next 2");
                    break;
                case 'B':
                    release("release");
                    commitSet("removal's commit");
                    probe("after the removal's commit");
                    submit(nil, "next 1");
                    submit(nil, "next 2");
                    break;
                case 'C':
                    commitSet("removal's commit");
                    submit(nil, "next 1");
                    release("release");
                    submit(nil, "next 2");
                    submit(nil, "next 3");
                    break;
            }
        }
        gStep = "end";
        say("case %s: right (%d cycles, %llu command buffers, each ended without error)", c.name, kCycles,
            (unsigned long long)value);
    }
    return 0;
}

// ---- The driver ----------------------------------------------------------------------------------------------------

// The newest .ips crash report that names `pid`, made since `since` (seconds since the epoch), or "".
std::string findReport(pid_t pid, time_t since) {
    const char* home = std::getenv("HOME");
    if (!home) return "";
    const std::string dir = std::string(home) + "/Library/Logs/DiagnosticReports";
    std::string best;
    time_t bestTime = 0;
    if (DIR* d = opendir(dir.c_str())) {
        while (dirent* e = readdir(d)) {
            const std::string n = e->d_name;
            if (n.size() < 4 || n.compare(n.size() - 4, 4, ".ips") != 0) continue;
            const std::string p = dir + "/" + n;
            struct stat st {};
            if (stat(p.c_str(), &st) != 0 || st.st_mtime + 1 < since) continue;
            std::ifstream f(p, std::ios::binary);
            std::string head(65536, '\0');
            f.read(head.data(), std::streamsize(head.size()));
            head.resize(size_t(f.gcount()));
            bool names = false;
            for (size_t at = head.find("\"pid\""); at != std::string::npos; at = head.find("\"pid\"", at + 5)) {
                size_t q = at + 5;
                while (q < head.size() && (head[q] == ' ' || head[q] == ':')) ++q;
                if (std::strtol(head.c_str() + q, nullptr, 10) == long(pid)) names = true;
            }
            if (names && st.st_mtime >= bestTime) best = p, bestTime = st.st_mtime;
        }
        closedir(d);
    }
    return best;
}

bool copyFile(const std::string& from, const std::string& to) {
    std::ifstream in(from, std::ios::binary);
    std::ofstream out(to, std::ios::binary);
    out << in.rdbuf();
    return bool(in) && bool(out);
}

int driver(const char* self, const std::string& reports, const std::string& only) {
    say("mtl4_reused_command_buffer_heap: cases %s, %d cycles each, one process each", only.empty() ? "all" : only.c_str(),
        kCycles);
    std::vector<std::string> base;
    for (char** e = environ; *e; ++e)
        if (std::strncmp(*e, "MTL_", 4) != 0 && std::strncmp(*e, "NSZombie", 8) != 0) base.push_back(*e);
    std::vector<std::string> verdicts;
    bool faulted = false, noRun = false;
    for (const Case& c : cases()) {
        if (!only.empty() && only.find(c.name) == std::string::npos) continue;
        std::vector<std::string> env = base;
        for (const char* kv : c.env) env.push_back(kv);
        std::vector<char*> envp;
        for (std::string& s : env) envp.push_back(s.data());
        envp.push_back(nullptr);
        std::string a0 = self, a1 = "--case", a2 = c.name;
        char* argv[] = {a0.data(), a1.data(), a2.data(), nullptr};
        std::string envText;
        for (const char* kv : c.env) envText += std::string(envText.empty() ? "" : " ") + kv;
        say("== case %s: %s [%s]", c.name, c.what, envText.c_str());
        const time_t start = time(nullptr);
        pid_t pid = 0;
        if (posix_spawn(&pid, self, nullptr, nullptr, argv, envp.data()) != 0) {
            say("== case %s: no-run: posix_spawn failed: %s", c.name, std::strerror(errno));
            verdicts.push_back(std::string(c.name) + "  no-run  (spawn failed)");
            noRun = true;
            continue;
        }
        int status = 0;
        bool killed = false;
        for (;;) {
            const pid_t r = waitpid(pid, &status, WNOHANG);
            if (r == pid) break;
            if (r < 0) {
                status = -1;
                break;
            }
            if (!killed && time(nullptr) - start > kChildBoundSeconds + kDriverGraceSeconds) {
                kill(pid, SIGKILL);  // this child only, by its pid
                killed = true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        std::string verdict, detail;
        if (killed) {
            verdict = "hang", detail = "killed by the driver past its bound";
        } else if (status != -1 && WIFEXITED(status)) {
            const int code = WEXITSTATUS(status);
            if (code == 0) verdict = "right";
            else if (code == 3) verdict = "hang", detail = "the child's watchdog";
            else if (code == 2) verdict = "no-run";
            else verdict = "fault", detail = "exit " + std::to_string(code);
        } else if (status != -1 && WIFSIGNALED(status)) {
            verdict = "fault", detail = std::string("signal ") + std::to_string(WTERMSIG(status)) + " (" +
                                        strsignal(WTERMSIG(status)) + ")";
        } else {
            verdict = "no-run", detail = "waitpid failed";
        }
        if (verdict == "fault" || verdict == "hang") faulted = true;
        if (verdict == "no-run") noRun = true;
        if (verdict == "fault" && WIFSIGNALED(status)) {
            std::string report;
            for (int s = 0; s < kReportWaitSeconds && report.empty(); ++s) {
                report = findReport(pid, start);
                if (report.empty()) std::this_thread::sleep_for(std::chrono::seconds(1));
            }
            if (report.empty()) {
                detail += "; no crash report for pid " + std::to_string(pid) + " within 30 s";
            } else {
                const std::string to = reports + "/case-" + c.name + "-" + std::to_string(pid) + ".ips";
                detail += copyFile(report, to) ? "; crash report copied as case-" + std::string(c.name) + "-" +
                                                     std::to_string(pid) + ".ips"
                                               : "; the crash report could not be copied";
            }
        }
        say("== case %s: %s%s%s", c.name, verdict.c_str(), detail.empty() ? "" : ": ", detail.c_str());
        verdicts.push_back(std::string(c.name) + "  " + verdict + "  (" + c.what + ")");
    }
    say("verdicts:");
    for (const std::string& v : verdicts) say("  %s", v.c_str());
    if (faulted) {
        say("FAULT: at least one legal sequence faulted or hung");
        return 1;
    }
    if (noRun) {
        say("NO-RUN: at least one case could not run");
        return 2;
    }
    say("PASS: every case read right");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IOLBF, 0);
    if (argc >= 3 && std::strcmp(argv[1], "--case") == 0) {
        for (const Case& c : cases())
            if (std::strcmp(c.name, argv[2]) == 0) return runCase(c);
        say("unknown case %s", argv[2]);
        return 2;
    }
    return driver(argv[0], argc >= 2 ? argv[1] : ".", argc >= 3 ? argv[2] : "");
}
