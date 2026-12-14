// mtl_heap_validation_repro.mm: Metal GPU validation faults at a Metal 4 queue commit after a placement heap leaves
// a residency set and is released, with no command buffer that names it pending.
//
// One file, Metal and Foundation only. Build and run (macOS 26 or later, an Apple GPU that supports Metal 4):
//
//   clang++ -std=c++17 -fobjc-arc -O1 mtl_heap_validation_repro.mm -framework Metal -framework Foundation \
//       -o mtl_heap_validation_repro
//   ./mtl_heap_validation_repro [directory for crash reports] [case letters, e.g. KLMN; all when absent]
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
// (addResidencySet:), a shared buffer in the set, and then, in each of 16 cycles:
//   1. a new placement heap (MTLHeapTypePlacement, private storage, untracked), added to the set and the set committed;
//   2. a 1024 x 1024 RGBA16Float render-target texture placed in it at offset 0 (newTextureWithDescriptor:offset:);
//      the texture itself is not added to the set (the heap's entry makes it resident);
//   3. a command buffer whose render pass clears and stores that texture, committed, and waited to its end through a
//      shared event the queue signals after it (so the GPU has finished every use of the heap);
//   4. the heap removed from the set (removeAllocation:), and then, in the case's order, the set committed, the texture
//      and the heap released (our last strong references dropped), and further command buffers committed and each
//      waited to its end. None of those later command buffers names the heap or the texture: each fills the shared
//      buffer from a compute encoder.
// Orders after step 4's removal ("next" is one later command buffer, committed and waited):
//   A  commit the set; release; next; next.
//   B  release; commit the set; next; next.
//   C  commit the set; next; release; next; next.
//   F  commit the set; next; next; release; next; next.
//   K  (control) the heap is neither removed nor released in the cycle: next; next. Every heap lives to the end.
// Cases (order, environment), run in this order, K first as the control that shows the program and the validation
// layer work:
//   K  K, MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1 MTL_DEBUG_LAYER_ERROR_MODE=assert (GPU validation)
//   A  A, GPU validation
//   B  B, GPU validation
//   C  C, GPU validation
//   D  A, MTL_DEBUG_LAYER=1 MTL_DEBUG_LAYER_ERROR_MODE=assert (API validation only)
//   E  A, NSZombieEnabled=YES (no Metal validation: a message from Metal to a released object shows as a named zombie)
//   F  F, GPU validation
//   G  A, GPU validation plus NSZombieEnabled=YES (the validation layer's message to a released object, if any, named)
//   H  B, NSZombieEnabled=YES (no Metal validation: does Metal itself message the heap released before the set commits)
//   I  B, API validation only
// Variants, each one change from its order under GPU validation unless named:
//   L  B, one MTL4CommandBuffer object for every commit: the one that rendered the texture is begun again (after its
//      completion and the allocator's reset) for each later commit ("You can reuse and repurpose each command buffer
//      indefinitely by starting over, encoding new commands, and committing it again", Apple, "Understanding the
//      Metal 4 core API")
//   M  A, as L
//   N  C, as L
//   O  B, as L, no Metal validation, NSZombieEnabled=YES
//   P  B, the "use" command buffer first dispatches a 32-bit fill kernel (compiled from source) whose arguments it
//      reaches through an argument table, a fresh table per encoder, then the render pass, which sets a viewport, a
//      scissor and an argument table of its own
//   Q  B, the texture released before the heap's removal (the heap still released after it, before the set's commit)
//   R  B, a new heap added to the set and the set committed between the removal's commit and the next queue commit
//   S  B, a buffer of the cycle's own (4 MiB + cycle x 320 KiB), in the set, filled in the "use" command buffer
//      before the pass, removed and released with the heap
//   T  L, with the heap removed and released in each cycle the previous cycle's (its texture last used one cycle,
//      three commits, earlier), the cycle's own kept for the next
//   U  L and P together: one command buffer object reused, its "use" recording the fill kernel and argument tables
// Race variants, order B under GPU validation unless named, 256 cycles each, each child bounded at 120 s. A completion
// thread waits for each committed command buffer (its event value), marks it delivered, which is what the main thread
// waits for, and then, after a random delay of 0 to 300 us, lets the buffer go; meanwhile the main thread goes on at
// once (the removal, the release, the set's commit, the next commit):
//   V  the completion thread drops the last references to the "use" buffer and its allocator (each command buffer
//      has an allocator of its own); every commit takes a new command buffer
//   W  the completion thread returns each buffer, with its allocator, to a pool under a mutex; the main thread takes
//      from the pool (resetting the allocator) and its "next 1" waits for and takes the very buffer that recorded the
//      heap's use, so that buffer, returned by the other thread, is begun again just before the first commit after
//      the release
//   X  W with no Metal validation, NSZombieEnabled=YES
// The race variants rest on the same order B ground as B, H and I. Threads: every command buffer and allocator is
// used by one thread at a time (the pool's mutex orders the return before the take), an allocator is reset only
// after its command buffer completed, and a command buffer is begun again only after its completion was delivered;
// the last release of an Objective-C object on another thread is ordinary reference counting.
// After each release, the child prints whether the heap and the texture were deallocated, read from __weak
// references: "alive" means something other than this program still holds the object (for example the residency set).
//
// Which sequences are legal. What the documentation says, and where it is silent:
//  * A Metal 4 command buffer does not retain what it uses, so an application keeps an object alive until the GPU
//    work that uses it completes: "each MTL4CommandBuffer instance doesn't create strong references to resources.
//    This is similar to creating an MTLCommandBuffer with the makeCommandBufferWithUnretainedReferences() method"
//    (Apple, "Understanding the Metal 4 core API"). Every case releases the heap and its texture only after the one
//    command buffer that used the texture has completed (step 3 waits for the queue's signal after it), and no later
//    command buffer names either object. No command buffer that names them is pending at any release.
//  * Removal from a residency set is staged and applied at the set's commit: removeAllocation: "Marks an allocation
//    to be removed from the set on the next commit call"; commit "Commits any pending adds/removes" (MTLResidencySet.h,
//    macOS SDK 27.2); "Finalize the removal of these resource allocations, and all others changes you stage, by calling
//    a residency set's commit() method" (Apple, removeAllocation(_:)). A resource "that the GPU no longer needs access
//    to" may be removed "even while the GPU is actively accessing other resources from the same residency set"
//    (Apple, MTLResidencySet). Every removal here comes after the GPU's last use of the heap.
//  * Silent: neither MTLResidencySet.h, MTLHeap.h, MTL4CommandQueue.h nor Apple's residency-set documentation
//    ("Simplifying GPU resource management with residency sets", MTLResidencySet, removeAllocation(_:)) says whether a
//    residency set holds a strong reference to an allocation added to it, whether it keeps one while a removal is
//    staged, or how long an application must keep an allocation alive after removing it or after the set's commit.
//    No statement asks that an allocation outlive its removal's commit, or the next queue commit.
//  * Cases K, A, C, D, E, F and G rest on the removal being committed before the release. Order A releases after
//    the removal's commit: by then the set no longer contains the heap, and no pending command buffer names it. Orders
//    C and F release later still. Order K releases nothing in a cycle.
//  * Cases B, H and I (order B) do not: they release while the removal is staged and not yet committed, so the set
//    still lists the heap (allAllocations "includes non-committed allocations"). This order is what our code does
//    today; whether it is legal is exactly what the documentation leaves open; it is included because it is the
//    observed fault and because main runs it on every frame-pool reclaim. No pending command buffer names the heap or
//    its texture at the release, and the fault observed is a message to a dead object in this process.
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
#include <condition_variable>
#include <deque>
#include <mutex>
#include <random>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

extern char** environ;

namespace {

constexpr int kCycles = 16;
constexpr int kChildBoundSeconds = 60;
constexpr uint64_t kWaitMs = 20000;
constexpr int kDriverGraceSeconds = 15;
constexpr int kReportWaitSeconds = 30;

// One change each, from the plain cycle (see the header's variants).
enum : unsigned {
    kReuse = 1,         // one MTL4CommandBuffer object for every commit, begun again after each completion
    kFrame = 2,         // the "use" command buffer: a compute fill kernel through an argument table, then the pass
    kTexFirst = 4,      // the texture released before the heap's removal
    kAddBetween = 8,    // a new heap added and the set committed between the removal's commit and the next commit
    kCycleScratch = 16,  // a buffer of the cycle's own, filled in the "use" command buffer, removed with the heap
    kLag = 32,           // the heap removed and released in a cycle is the previous cycle's, not this one's
    kRaceDrop = 64,      // a completion thread waits for each command buffer, wakes the main thread, then drops
                         // the command buffer's and its allocator's last references
    kRacePool = 128      // as kRaceDrop, but the completion thread returns them to a pool the main thread takes
                         // from; the next commit after a release takes the very buffer that recorded the heap's use
};
constexpr int kRaceCycles = 256;
constexpr int kRaceBoundSeconds = 120;

struct Case {
    const char* name;
    char order;
    std::vector<const char*> env;
    const char* what;
    unsigned flags = 0;
    int cycles = kCycles;
    int bound = kChildBoundSeconds;
};

const std::vector<const char*> kGpuValidation = {"MTL_DEBUG_LAYER=1", "MTL_SHADER_VALIDATION=1",
                                                 "MTL_DEBUG_LAYER_ERROR_MODE=assert"};

std::vector<Case> cases() {
    std::vector<const char*> gz = kGpuValidation;
    gz.push_back("NSZombieEnabled=YES");
    return {
        {"K", 'K', kGpuValidation, "control: no removal and no release in the cycle (GPU validation)"},
        {"A", 'A', kGpuValidation, "commit the set; release; next; next (GPU validation)"},
        {"B", 'B', kGpuValidation, "release; commit the set; next; next (GPU validation)"},
        {"C", 'C', kGpuValidation, "commit the set; next; release; next; next (GPU validation)"},
        {"D", 'A', {"MTL_DEBUG_LAYER=1", "MTL_DEBUG_LAYER_ERROR_MODE=assert"}, "order A (API validation only)"},
        {"E", 'A', {"NSZombieEnabled=YES"}, "order A (no Metal validation, zombies on)"},
        {"F", 'F', kGpuValidation, "commit the set; next; next; release; next; next (GPU validation)"},
        {"G", 'A', gz, "order A (GPU validation, zombies on)"},
        {"H", 'B', {"NSZombieEnabled=YES"}, "order B (no Metal validation, zombies on)"},
        {"I", 'B', {"MTL_DEBUG_LAYER=1", "MTL_DEBUG_LAYER_ERROR_MODE=assert"}, "order B (API validation only)"},
        {"L", 'B', kGpuValidation, "order B, one command buffer object reused for every commit (GPU validation)", kReuse},
        {"M", 'A', kGpuValidation, "order A, one command buffer object reused for every commit (GPU validation)", kReuse},
        {"N", 'C', kGpuValidation, "order C, one command buffer object reused for every commit (GPU validation)", kReuse},
        {"O", 'B', {"NSZombieEnabled=YES"}, "order B, one command buffer object reused (no Metal validation, zombies on)",
         kReuse},
        {"P", 'B', kGpuValidation, "order B, the use buffer a fill kernel through an argument table, then the pass", kFrame},
        {"Q", 'B', kGpuValidation, "order B, the texture released before the heap's removal (GPU validation)", kTexFirst},
        {"R", 'B', kGpuValidation, "order B, a new heap added and committed before the next commit (GPU validation)",
         kAddBetween},
        {"S", 'B', kGpuValidation, "order B, a cycle's own buffer, filled in the use buffer, removed with the heap",
         kCycleScratch},
        {"T", 'B', kGpuValidation, "order B, one command buffer reused, the heap freed the previous cycle's",
         kReuse | kLag},
        {"U", 'B', kGpuValidation, "order B, one command buffer reused, the use buffer a fill kernel then the pass",
         kReuse | kFrame},
        {"V", 'B', kGpuValidation, "order B, a completion thread wakes the main thread, then drops the use buffer",
         kRaceDrop, kRaceCycles, kRaceBoundSeconds},
        {"W", 'B', kGpuValidation, "order B, a completion thread returns each buffer to a pool; the next commit takes the "
         "use buffer", kRacePool, kRaceCycles, kRaceBoundSeconds},
        {"X", 'B', {"NSZombieEnabled=YES"}, "W with no Metal validation, zombies on", kRacePool, kRaceCycles,
         kRaceBoundSeconds},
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

// ---- One case, in its own process ----------------------------------------------------------------------------------

int runCase(const Case& c) {
    gCaseName = c.name;
    const int bound = c.bound;
    std::thread([bound] {
        std::this_thread::sleep_for(std::chrono::seconds(bound));
        hang(bound == 60 ? "the 60 s watchdog fired" : "the 120 s watchdog fired");
    }).detach();
    std::string seen;
    for (const char* k : {"MTL_DEBUG_LAYER", "MTL_SHADER_VALIDATION", "MTL_DEBUG_LAYER_ERROR_MODE", "NSZombieEnabled"}) {
        const char* v = std::getenv(k);
        seen += std::string(" ") + k + "=" + (v ? v : "(unset)");
    }
    @autoreleasepool {
        id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
        if (!dev) {
            say("case %s: no-run: no Metal device", c.name);
            _exit(2);
        }
        say("case %s: %s; device %s (%s), %s;%s", c.name, c.what, dev.name.UTF8String,
            NSStringFromClass([(id)dev class]).UTF8String,
            NSProcessInfo.processInfo.operatingSystemVersionString.UTF8String, seen.c_str());
        if (![dev supportsFamily:MTLGPUFamilyMetal4]) {
            say("case %s: no-run: the device does not support MTLGPUFamilyMetal4", c.name);
            _exit(2);
        }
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
        if (!queue || !set || !allocator || !event || !scratch) {
            say("case %s: no-run: queue, residency set, allocator, event or buffer not made (%s)", c.name,
                err ? err.localizedDescription.UTF8String : "no error given");
            _exit(2);
        }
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
        // One command buffer: a clear-and-store render pass of `target`, or a fill of the shared buffer when `target`
        // is nil; committed, then waited to its end through the event the queue signals after it.
        // The frame shape (kFrame): a 32-bit fill kernel reached through an argument table holding the address of
        // its pushed arguments, a fresh table for each encoder, as a renderer under the debug layer might record it.
        id<MTLComputePipelineState> fill32 = nil;
        id<MTLBuffer> push = nil;
        if (c.flags & kFrame) {
            NSString* src = @"#include <metal_stdlib>\n"
                             "struct P { device uint* dst; uint count; uint value; };\n"
                             "kernel void fill32(constant P& p [[buffer(0)]], uint i [[thread_position_in_grid]]) {\n"
                             "    if (i < p.count) p.dst[i] = p.value;\n"
                             "}\n";
            id<MTLLibrary> lib = [dev newLibraryWithSource:src options:nil error:&err];
            id<MTLFunction> fn = lib ? [lib newFunctionWithName:@"fill32"] : nil;
            fill32 = fn ? [dev newComputePipelineStateWithFunction:fn error:&err] : nil;
            push = [dev newBufferWithLength:4096
                                    options:MTLResourceStorageModeShared | MTLResourceHazardTrackingModeUntracked];
            if (!fill32 || !push) {
                say("case %s: no-run: the fill kernel or its push buffer not made (%s)", c.name,
                    err ? err.localizedDescription.UTF8String : "no error given");
                _exit(2);
            }
            [set addAllocation:push];
            [set commit];
        }
        auto newTable = [&]() -> id<MTL4ArgumentTable> {
            MTL4ArgumentTableDescriptor* ad = [MTL4ArgumentTableDescriptor new];
            ad.maxBufferBindCount = 31;
            ad.initializeBindings = YES;
            NSError* e = nil;
            id<MTL4ArgumentTable> t = [dev newArgumentTableWithDescriptor:ad error:&e];
            if (!t) {
                say("case %s: no-run: no argument table (%s)", c.name, e ? e.localizedDescription.UTF8String : "");
                _exit(2);
            }
            return t;
        };
        id<MTL4CommandBuffer> reused = nil;  // kReuse: the one command buffer object
        auto submit = [&](id<MTLTexture> target, const char* step, id<MTLBuffer> cycleBuffer = nil) {
            @autoreleasepool {
                gStep = step;
                id<MTL4CommandBuffer> cb = nil;
                if (c.flags & kReuse) {
                    if (!reused) reused = [dev newCommandBuffer];
                    cb = reused;
                } else {
                    cb = [dev newCommandBuffer];
                }
                [cb beginCommandBufferWithAllocator:allocator];
                if (target && cycleBuffer) {
                    id<MTL4ComputeCommandEncoder> e = [cb computeCommandEncoder];
                    [e fillBuffer:cycleBuffer range:NSMakeRange(0, cycleBuffer.length) value:0x5a];
                    [e endEncoding];
                }
                if (target && (c.flags & kFrame)) {
                    struct {
                        uint64_t dst;
                        uint32_t count, value;
                    } args{scratch.gpuAddress, 1024, 0x01020304u};
                    std::memcpy(push.contents, &args, sizeof args);
                    id<MTL4ArgumentTable> table = newTable();
                    [table setAddress:push.gpuAddress atIndex:0];
                    id<MTL4ComputeCommandEncoder> e = [cb computeCommandEncoder];
                    [e setArgumentTable:table];
                    [e setComputePipelineState:fill32];
                    [e dispatchThreadgroups:MTLSizeMake(16, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
                    [e endEncoding];
                }
                if (target) {
                    MTL4RenderPassDescriptor* rp = [MTL4RenderPassDescriptor new];
                    rp.colorAttachments[0].texture = target;
                    rp.colorAttachments[0].loadAction = MTLLoadActionClear;
                    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
                    rp.colorAttachments[0].clearColor = MTLClearColorMake(0.25, 0.5, 0.75, 1.0);
                    id<MTL4RenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
                    if (c.flags & kFrame) {
                        [e setViewport:MTLViewport{0, 0, double(target.width), double(target.height), 0, 1}];
                        [e setScissorRect:MTLScissorRect{0, 0, target.width, target.height}];
                        [e setArgumentTable:newTable() atStages:MTLRenderStageVertex | MTLRenderStageFragment];
                    }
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
                    std::fflush(stdout);
                    _exit(4);
                }
            }
        };
        auto commitSet = [&](const char* step) {
            gStep = step;
            say("case %s: cycle %d: %s: residency set commit", c.name, gCycle.load(), step);
            [set commit];
        };

        // The completion thread (kRaceDrop, kRacePool): it waits for each committed command buffer in order, then
        // marks it delivered (which wakes the main thread), then, after a random delay of 0 to 300 us, drops its
        // references to the buffer and its allocator (kRaceDrop: the last ones) or returns both to the pool (kRacePool).
        struct Job {
            uint64_t value;
            id<MTL4CommandBuffer> cb;
            id<MTL4CommandAllocator> allocator;
        };
        std::mutex rm;
        std::condition_variable rcv;
        std::deque<Job> jobs;
        uint64_t delivered = 0;
        bool stopping = false, stopped = false;
        NSMutableArray* poolBuffers = [NSMutableArray array];     // under rm
        NSMutableArray* poolAllocators = [NSMutableArray array];  // under rm, index for index with poolBuffers
        const bool race = (c.flags & (kRaceDrop | kRacePool)) != 0, pooled = (c.flags & kRacePool) != 0;
        if (race) {
            std::thread([&] {
                std::mt19937 rng(20261214u);
                std::uniform_int_distribution<int> delay(0, 300);
                for (;;) {
                    Job j;
                    {
                        std::unique_lock<std::mutex> l(rm);
                        rcv.wait(l, [&] { return stopping || !jobs.empty(); });
                        if (jobs.empty()) {
                            stopped = true;
                            rcv.notify_all();
                            return;
                        }
                        j = std::move(jobs.front());
                        jobs.pop_front();
                    }
                    @autoreleasepool {
                        if (![event waitUntilSignaledValue:j.value timeoutMS:kWaitMs])
                            hang("a command buffer did not end in 20 s (the completion thread)");
                        {
                            std::lock_guard<std::mutex> l(rm);
                            delivered = j.value;
                        }
                        rcv.notify_all();
                        std::this_thread::sleep_for(std::chrono::microseconds(delay(rng)));
                        if (pooled) {
                            std::lock_guard<std::mutex> l(rm);
                            [poolBuffers addObject:j.cb];
                            [poolAllocators addObject:j.allocator];
                        }
                        j.cb = nil;
                        j.allocator = nil;
                    }
                    rcv.notify_all();
                }
            }).detach();
        }
        auto loud = [&] { return gCycle.load() < 8 || gCycle.load() % 32 == 0; };
        // One command buffer on the race path: from the pool (kRacePool; `want`, when set, the one to take, waited
        // for up to 20 s) or new, with its allocator (reset when taken from the pool); a render pass of `target` or a
        // fill of the shared buffer; committed; handed to the completion thread; then delivered. Returns the buffer's
        // address, for a later `want`.
        auto raceSubmit = [&](id<MTLTexture> target, const char* step, const void* want) -> const void* {
            const void* used = nullptr;
            @autoreleasepool {
                gStep = step;
                id<MTL4CommandBuffer> cb = nil;
                id<MTL4CommandAllocator> al = nil;
                if (pooled) {
                    std::unique_lock<std::mutex> l(rm);
                    auto find = [&]() -> NSUInteger {
                        if (!want) return poolBuffers.count ? poolBuffers.count - 1 : NSNotFound;
                        for (NSUInteger k = 0; k < poolBuffers.count; ++k)
                            if ((__bridge const void*)poolBuffers[k] == want) return k;
                        return NSNotFound;
                    };
                    NSUInteger at = find();
                    if (want && at == NSNotFound) {
                        if (!rcv.wait_for(l, std::chrono::milliseconds(kWaitMs), [&] { return (at = find()) != NSNotFound; }))
                            hang("the use buffer was not returned to the pool in 20 s");
                    }
                    if (at != NSNotFound) {
                        cb = poolBuffers[at];
                        al = poolAllocators[at];
                        [poolBuffers removeObjectAtIndex:at];
                        [poolAllocators removeObjectAtIndex:at];
                    }
                }
                if (al) [al reset];
                if (!cb) cb = [dev newCommandBuffer];
                if (!al) al = [dev newCommandAllocator];
                used = (__bridge const void*)cb;
                [cb beginCommandBufferWithAllocator:al];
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
                if (loud()) say("case %s: cycle %d: %s: queue commit", c.name, gCycle.load(), step);
                id<MTL4CommandBuffer> cbs[1] = {cb};
                [queue commit:cbs count:1 options:options];
                [queue signalEvent:event value:++value];
                const uint64_t mine = value;
                {
                    std::lock_guard<std::mutex> l(rm);
                    jobs.push_back({mine, cb, al});
                }
                rcv.notify_all();
                cb = nil, al = nil;  // the completion thread holds them now
                std::unique_lock<std::mutex> l(rm);
                if (!rcv.wait_for(l, std::chrono::milliseconds(kWaitMs + 1000), [&] { return delivered >= mine; }))
                    hang("a command buffer was not delivered in 21 s");
            }
            NSString* gpuError = nil;
            @synchronized(gpuErrors) {
                gpuError = gpuErrors.firstObject;
            }
            if (gpuError) {
                say("case %s: fault: command buffer error at step '%s': %s", c.name, step, gpuError.UTF8String);
                _exit(4);
            }
            return used;
        };

        NSMutableArray* kept = [NSMutableArray array];
        id<MTLHeap> lagHeap = nil;        // kLag: the previous cycle's heap and texture
        id<MTLTexture> lagTex = nil;
        for (int i = 0; i < c.cycles; ++i) {
            gCycle = i;
            id<MTLHeap> heap;
            id<MTLTexture> tex;
            id<MTLBuffer> cycleBuffer;
            @autoreleasepool {
                if (c.flags & kCycleScratch) {
                    cycleBuffer = [dev newBufferWithLength:(4u << 20) + uint64_t(i) * (320u << 10)
                                                   options:MTLResourceStorageModeShared |
                                                           MTLResourceHazardTrackingModeUntracked];
                    if (!cycleBuffer) {
                        say("case %s: no-run: the cycle's buffer not made", c.name);
                        _exit(2);
                    }
                    [set addAllocation:cycleBuffer];
                }
                heap = [dev newHeapWithDescriptor:hd];
                if (!heap) {
                    say("case %s: no-run: heap not made", c.name);
                    _exit(2);
                }
                [set addAllocation:heap];
                [set commit];
                tex = [heap newTextureWithDescriptor:td offset:0];
                if (!tex) {
                    say("case %s: no-run: texture not placed", c.name);
                    _exit(2);
                }
            }
            if (race) {  // order B on the race path
                const void* useBuffer = raceSubmit(tex, "use", nullptr);
                __weak id<MTLHeap> weakHeap = heap;
                __weak id<MTLTexture> weakTex = tex;
                gStep = "remove";
                [set removeAllocation:heap];
                gStep = "release";
                @autoreleasepool {
                    tex = nil;
                    heap = nil;
                }
                {
                    id<MTLTexture> t = weakTex;
                    id<MTLHeap> h = weakHeap;
                    if (loud())
                        say("case %s: cycle %d: release: released; texture %s, heap %s", c.name, i,
                            t ? "alive" : "deallocated", h ? "alive" : "deallocated");
                }
                gStep = "removal's commit";
                if (loud()) say("case %s: cycle %d: removal's commit: residency set commit", c.name, i);
                [set commit];
                raceSubmit(nil, "next 1", pooled ? useBuffer : nullptr);
                raceSubmit(nil, "next 2", nullptr);
                continue;
            }
            submit(tex, "use", cycleBuffer);  // the only command buffer that names them; ended when this returns
            if (c.flags & kLag) {  // this cycle frees the previous cycle's heap and keeps its own for the next
                std::swap(heap, lagHeap);
                std::swap(tex, lagTex);
                if (!heap) {
                    submit(nil, "next 1");
                    submit(nil, "next 2");
                    continue;
                }
            }
            __weak id<MTLHeap> weakHeap = heap;
            __weak id<MTLTexture> weakTex = tex;
            auto release = [&](const char* step) {
                gStep = step;
                @autoreleasepool {
                    tex = nil;
                    heap = nil;
                    cycleBuffer = nil;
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
            if (c.flags & kTexFirst) {
                @autoreleasepool {
                    tex = nil;
                }
                probe("the texture released before the removal");
            }
            gStep = "remove";
            [set removeAllocation:heap];
            if (cycleBuffer) [set removeAllocation:cycleBuffer];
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
                    if (c.flags & kAddBetween) {
                        @autoreleasepool {
                            id<MTLHeap> added = [dev newHeapWithDescriptor:hd];
                            if (!added) {
                                say("case %s: no-run: the added heap not made", c.name);
                                _exit(2);
                            }
                            [set addAllocation:added];
                            [kept addObject:added];
                        }
                        commitSet("an added heap's commit");
                    }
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
                case 'F':
                    commitSet("removal's commit");
                    submit(nil, "next 1");
                    submit(nil, "next 2");
                    release("release");
                    submit(nil, "next 3");
                    submit(nil, "next 4");
                    break;
            }
        }
        if (race) {  // the completion thread drains and stops before the verdict
            std::unique_lock<std::mutex> l(rm);
            stopping = true;
            rcv.notify_all();
            if (!rcv.wait_for(l, std::chrono::seconds(20), [&] { return stopped; }))
                hang("the completion thread did not stop in 20 s");
        }
        gStep = "end";
        say("case %s: right (%d cycles, %llu command buffers, each ended without error)", c.name, c.cycles,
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
    say("mtl_heap_validation_repro: cases %s, %d cycles each, one process each", only.empty() ? "all" : only.c_str(),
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
            if (!killed && time(nullptr) - start > c.bound + kDriverGraceSeconds) {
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
