// The frame loop's NVENC sink (loop_encoder.h). The session's settings are nvenc_sink.cpp's (the present path's), except
// that whole pictures of 1,080 lines and more are split over two engines. CUDA and NVENC are loaded at run time through FFmpeg's nv-codec-headers. On Linux
// NVENC runs in synchronous mode: a picture is submitted on one thread, and its bitstream collected with a blocking lock
// on another, in the order they were submitted.
#include "cell_rule.h"
#include "loop_parts.h"
#include "palladion/gpu/export.h"
#include "palladion/media/hevc_cells.h"
#include "palladion/media/hevc_messages.h"
#include "palladion/media/hevc_repeats.h"
#include "palladion/media/loop_encoder.h"
#include "palladion/render/loop/outputs.h"
#include "quantizer.h"

#include <ffnvcodec/dynlink_loader.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <functional>
#include <mutex>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <utility>

#include <dlfcn.h>
#include <time.h>
#include <unistd.h>

namespace palladion::media {

namespace {

using Clock = std::chrono::steady_clock;
uint64_t since(Clock::time_point t) {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - t).count());
}

uint64_t threadCpu() {
    timespec t{};
    ::clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return uint64_t(t.tv_sec) * 1'000'000'000 + uint64_t(t.tv_nsec);
}

// The drain's bound: a session that returns nothing for this long has stopped.
constexpr auto kDrainBound = std::chrono::seconds(10);

// The most pictures from one the encoder keeps to the next it makes, just under what the writer can number (2^15).
constexpr uint32_t kReach = 32000;

// Frames between key frames.
uint32_t keyInterval(const LoopEncoderOptions& o) {
    return o.keyframeInterval ? o.keyframeInterval : std::max(1u, 2 * o.format.rate.num / o.format.rate.den);
}

// The surface's bytes from one row to the next, and its samples as NVENC names them.
uint32_t pitchOf(const VideoFormat& f) { return render::loop::surface_pitch(f.width, f.bits); }
NV_ENC_BUFFER_FORMAT samplesOf(const VideoFormat& f) {
    return f.bits == 10 ? NV_ENC_BUFFER_FORMAT_YUV420_10BIT : NV_ENC_BUFFER_FORMAT_NV12;
}

// A copy that a copy engine of the card makes beside the shaders, where the driver has it (cuMemcpy3DBatchAsync of CUDA
// 13.1 and later; nv-codec-headers don't declare it).
struct CopyBeside {
    struct Operand {
        enum class Type : int32_t { Pointer = 1, Array = 2 } type;
        union {
            struct { CUdeviceptr at; size_t rowLength, layerHeight; int32_t hint[2]; } pointer;
            struct { CUarray array; size_t x, y, z; } array;
        };
    };
    struct Op {  // sizes in the array's elements
        Operand from, to;
        size_t width, height, depth;
        int32_t sourceOrder;  // 1: the source as the stream has it by then
        uint32_t flags;       // 1: beside the shaders' work
    };
    static_assert(sizeof(Op) == 112);
    using Function = CUresult (*)(size_t count, Op* ops, unsigned long long flags, CUstream stream);
};

// CUDA on the layer's card: the driver's functions and one context.
class Cuda {
public:
    ~Cuda() {
        if (library_) ::dlclose(library_);
        if (ctx) f->cuCtxDestroy(ctx);
        if (nvenc) nvenc_free_functions(&nvenc);
        if (f) cuda_free_functions(&f);
    }
    // Empty, or why there is none.
    std::string open(const std::array<uint8_t, 16>& uuid) {
        if (cuda_load_functions(&f, nullptr) < 0 || nvenc_load_functions(&nvenc, nullptr) < 0)
            return "cannot load libcuda.so.1 or libnvidia-encode.so.1 (the NVIDIA driver)";
        if (std::string why = check("cuInit", f->cuInit(0)); !why.empty()) return why;
        if ((library_ = ::dlopen("libcuda.so.1", RTLD_NOW)))
            copyBeside = reinterpret_cast<CopyBeside::Function>(::dlsym(library_, "cuMemcpy3DBatchAsync_v2"));
        int n = 0;
        if (std::string why = check("cuDeviceGetCount", f->cuDeviceGetCount(&n)); !why.empty()) return why;
        for (int i = 0; i < n; ++i) {
            CUdevice d = 0;
            CUuuid u;
            if (std::string why = check("cuDeviceGet", f->cuDeviceGet(&d, i)); !why.empty()) return why;
            if (std::string why = check("cuDeviceGetUuid", f->cuDeviceGetUuid(&u, d)); !why.empty()) return why;
            if (std::memcmp(u.bytes, uuid.data(), uuid.size()) != 0) continue;
            std::string why = check("cuCtxCreate", f->cuCtxCreate(&ctx, CU_CTX_SCHED_BLOCKING_SYNC, d));
            CUcontext c;
            if (why.empty()) f->cuCtxPopCurrent(&c);  // made current on this thread; every user pushes it
            return why;
        }
        return "no CUDA device has the Vulkan device's UUID";
    }
    std::string check(const char* what, CUresult r) const {
        if (r == CUDA_SUCCESS) return {};
        const char* name = nullptr;
        if (f->cuGetErrorName) f->cuGetErrorName(r, &name);
        return std::string(what) + " failed: " + std::to_string(int(r)) + (name ? std::string(" ") + name : "");
    }

    CudaFunctions* f = nullptr;
    NvencFunctions* nvenc = nullptr;
    CUcontext ctx = nullptr;
    CopyBeside::Function copyBeside = nullptr;  // none: an older driver

private:
    void* library_ = nullptr;
};

// The context current on this thread for a scope.
struct Current {
    const Cuda& c;
    explicit Current(const Cuda& c) : c(c) { c.f->cuCtxPushCurrent(c.ctx); }
    ~Current() {
        CUcontext x;
        c.f->cuCtxPopCurrent(&x);
    }
};

// From this height on, the driver splits one session's pictures over two engines by itself, at P1 and the high-quality
// tuning (NVENC's programming guide, split frame encoding): measured on cards with two and four.
constexpr uint32_t kSplitFrom = 2112;
// From this height on it is told to (one engine: it doesn't). Two sessions of whole pictures would keep two engines busy
// without it, and code each picture with 11% less work. But the driver lets the sessions take turns, a picture each, so a
// video half in cells beside one in whole pictures of one engine got no more pictures coded than that one, and left the
// other engine idle (docs/doperpowers/plans/2026-12-22-c12-n4-strips.md, "At 1080p").
constexpr uint32_t kTellSplitFrom = 1080;
bool toldToSplit(uint32_t height) { return height >= kTellSplitFrom && height < kSplitFrom; }

// CUDA, opening on a thread of its own from the start.
class NvencHost final : public LoopEncoderHost {
public:
    explicit NvencHost(const std::array<uint8_t, 16>& uuid)
        : opener_([this, uuid] {
              std::string why = cuda_.open(uuid);
              {
                  std::lock_guard l(m_);
                  failure_ = std::move(why);
                  open_ = true;
              }
              opened_.notify_all();
          }) {}
    ~NvencHost() override { opener_.join(); }
    std::string opened() override {
        std::unique_lock l(m_);
        opened_.wait(l, [&] { return open_; });
        return failure_;
    }
    uint32_t sessions(const VideoFormat& f) override {
        if (!opened().empty()) return 1;
        // Not counted before it is asked for: only a session can count, and one more beside the first video's own would
        // delay it, or take its place where the driver limits them.
        std::lock_guard l(counting_);
        if (!engines_) engines_ = countEngines();
        const uint32_t engines = std::max(engines_, 1u);
        // Below kSplitFrom a second one pays also where each uses both engines: a session is now and then without its next
        // picture, and the other one then has them. At 4K, where pictures always wait for the engines, it gives nothing.
        return f.height >= kSplitFrom ? (engines + 1) / 2 : engines;
    }
    const Cuda& cuda() const { return cuda_; }  // after opened()

private:
    // 0 where no session could be asked: the next caller tries again.
    uint32_t countEngines() const {
        Current c(cuda_);
        NV_ENCODE_API_FUNCTION_LIST fl{NV_ENCODE_API_FUNCTION_LIST_VER};
        if (cuda_.nvenc->NvEncodeAPICreateInstance(&fl) != NV_ENC_SUCCESS) return 0;
        NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS op{NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS_VER};
        op.device = cuda_.ctx;
        op.deviceType = NV_ENC_DEVICE_TYPE_CUDA;
        op.apiVersion = NVENCAPI_VERSION;
        void* session = nullptr;
        int engines = 0;
        if (fl.nvEncOpenEncodeSessionEx(&op, &session) == NV_ENC_SUCCESS) {
            NV_ENC_CAPS_PARAM p{NV_ENC_CAPS_PARAM_VER};
            p.capsToQuery = NV_ENC_CAPS_NUM_ENCODER_ENGINES;
            if (fl.nvEncGetEncodeCaps(session, NV_ENC_CODEC_HEVC_GUID, &p, &engines) != NV_ENC_SUCCESS) engines = 0;
        }
        if (session) fl.nvEncDestroyEncoder(session);
        return uint32_t(std::max(engines, 0));
    }

    Cuda cuda_;
    std::mutex m_;
    std::condition_variable opened_;
    bool open_ = false;
    std::string failure_;
    std::mutex counting_;
    uint32_t engines_ = 0;  // 0: not counted yet
    std::thread opener_;  // last: it uses all of the above
};

struct Slot {
    std::shared_ptr<gpu::Surface> surface;
    CUexternalMemory memory = nullptr;
    CUdeviceptr at = 0;
    // CUDA's view of the surface, made ahead of its first picture. Under importM_ until Done.
    enum class Import { None, Running, Done } import = Import::None;
    std::string importFailure;
    NV_ENC_REGISTERED_PTR registered = nullptr;  // with the whole pictures' session, from its first one there on, if it reads surfaces
    // While a picture of it is with a session, for each of them:
    struct Place {
        NV_ENC_OUTPUT_PTR bitstream = nullptr;
        NV_ENC_INPUT_PTR mapped = nullptr;
        int32_t input = -1;  // which of the session's, if it has its own
    };
    std::vector<Place> places;
    // Its bitstream or its input did not come back: the encoder may still read it, so nothing writes it again. The
    // session, which the failure ends, lets go of it.
    bool lost = false;
};

// Where a picture or a cell waits for its session: the card copies it there from the surface. In the encoder's own layout, in
// blocks, where the driver has a copy that takes nothing from the shaders. A picture in rows is laid out in blocks by the
// driver, on the shaders, and that slowed the drawing beside it by a tenth and more
// (docs/doperpowers/plans/2026-12-26-c12-n4-blocks.md).
// Without such a copy a whole picture is read from the surface, and a cell from a copy in rows. The session could read a cell
// from the surface too, but only from a place that was registered with it, and for each surface at each new cell that took
// the submitting thread 0.1 to 0.3 ms while the encoder was busy, more than the encoder takes for a small cell.
struct Input {
    CUdeviceptr at = 0;         // in rows,
    CUarray blocks = nullptr;   // or in blocks
    NV_ENC_REGISTERED_PTR registered = nullptr;
};
// How many a session has at most: a submission then waits for one, which paces it as a full ring does. A large cell keeps
// the encoder busy for longer, and its inputs are most of the memory.
constexpr size_t inputs(bool cell, uint32_t rows, uint32_t height) { return cell && 2 * rows > height ? 4 : 8; }
// The fewest rows of an input in blocks. A lower one has smaller blocks, which the encoder reads wrong.
constexpr uint32_t kBlocksRows = 256;

// An encoder session: the whole picture's, or one for a cell, which can be another at each key frame.
struct Session {
    HevcCell at;  // what it codes; as opened, the largest it can
    bool cell = false;
    void* enc = nullptr;
    NV_ENC_PRESET_CONFIG config{};
    NV_ENC_INITIALIZE_PARAMS init{};  // names config, so a Session stays where it is
    std::vector<uint8_t> sets;        // the parameter sets it states
    bool used = false;                // since it was opened or reset
    uint32_t finer = 0;               // than the stream's quantiser, by its settings now
    std::vector<NV_ENC_OUTPUT_PTR> buffers;  // for bitstreams, every one; the committer's own
    std::vector<NV_ENC_OUTPUT_PTR> free;     // of them, those no picture has; under the encoder's buffersM_
    bool blocks = false;            // its inputs are in blocks
    CUstream stream = nullptr;      // what orders the copies to those before the encoder's reading
    uint32_t most = 0;              // the rows it was opened for, and an input has
    std::vector<Input> inputs;      // the committer's own, but the first, which comes with the session
    std::vector<int32_t> freeInputs;  // of them, by number; under buffersM_
};

// How many cells a picture has at most, and under how many tenths of whole pictures' cost they are chosen
// (docs/doperpowers/plans/2026-12-25-c12-n4-cells.md). None below 1080p, where what a cell costs whatever its size is most
// of a picture's.
struct CellLimits {
    uint32_t most, under;
};
CellLimits cellLimits(const LoopEncoderOptions& o) {
    const VideoFormat& f = o.format;
    if (!o.cells || f.height < 1080 || f.width > CellFit::kWidest) return {0, 0};
    return {12, f.height >= kSplitFrom ? 7u : 8u};
}
// The height of the largest cell that the i-th tallest of a picture can be, from 1: both sides of a cut are as high as the
// picture together. So twelve sessions hold the pictures of five and not of twelve.
uint32_t tallest(uint32_t i, uint32_t height) {
    return std::min(height, (2 * height / i + CellFit::kBlock - 1) / CellFit::kBlock * CellFit::kBlock);
}
// The cells of a part, and the session that codes each.
struct Seats {
    std::shared_ptr<const std::vector<HevcCell>> cells;
    std::vector<uint8_t> session;
};

// How many pictures behind a key frame the choice of cells looks at. The loop needs the rest of the ring: a fixed share
// of it, so that the choice does not depend on which surfaces happen to be free.
uint32_t ahead(uint32_t ring) { return std::min(8u, ring / 4); }

class NvencLoopEncoder final : public LoopEncoder {
public:
    NvencLoopEncoder(const LoopEncoderOptions& o, std::shared_ptr<NvencHost> host)
        : limits(cellLimits(o)), o_(o), host_(std::move(host)), cuda_(host_->cuda()) {}
    ~NvencLoopEncoder() override {
        if (!opener_.joinable()) return;  // no more than surfaces was made, and the host may still be opening
        {
            std::lock_guard l(openM_);
            leaving_ = true;
        }
        opened_.notify_all();
        importer_.join();
        opener_.join();
        // In dependency order: the session's resources, the session, CUDA's view of the memory, the surfaces, the host.
        if (cuda_.ctx) {
            Current c(cuda_);
            for (size_t i = 0; i < sessions_.size(); ++i) {
                void* enc = sessions_[i].enc;
                if (!enc) continue;
                for (Slot& s : slots) {
                    if (s.places[i].mapped) fl_.nvEncUnmapInputResource(enc, s.places[i].mapped);
                    if (!i && s.registered) fl_.nvEncUnregisterResource(enc, s.registered);
                }
                for (const Input& in : sessions_[i].inputs)
                    if (in.registered) fl_.nvEncUnregisterResource(enc, in.registered);
                for (NV_ENC_OUTPUT_PTR b : sessions_[i].buffers) fl_.nvEncDestroyBitstreamBuffer(enc, b);
                fl_.nvEncDestroyEncoder(enc);
                for (const Input& in : sessions_[i].inputs) free(in);
                if (sessions_[i].stream) cuda_.f->cuStreamDestroy(sessions_[i].stream);
            }
            for (Slot& s : slots) {
                if (s.at) cuda_.f->cuMemFree(s.at);
                if (s.memory) cuda_.f->cuDestroyExternalMemory(s.memory);
            }
        }
        slots.clear();
    }

    const VideoFormat& format() const override { return o_.format; }
    uint32_t ring() const override { return uint32_t(slots.size()); }

    // Makes the surfaces, which the loop needs at once, and starts the rest on the opening thread.
    std::string open(gpu::Device& d) {
        const auto t = Clock::now();
        const VideoFormat& f = o_.format;
        sessions_ = std::vector<Session>(1 + limits.most);
        for (uint32_t i = 0; i < sessions_.size(); ++i)
            sessions_[i].cell = i != 0, sessions_[i].most = i ? tallest(i, f.height) : f.height, sessions_[i].at = {0, 0, f.width, sessions_[i].most};
        slots.resize(std::max(o_.ring, 1u));
        for (Slot& s : slots) s.places.resize(sessions_.size());
        for (size_t i = 0; i < slots.size(); ++i)
            if (std::string why = makeSurface(d, slots[i], i); !why.empty()) return why;
        opening_.surfacesNs = since(t);
        opener_ = std::thread([this, t] {
            std::string why = openRest();
            std::unique_lock l(openM_);
            opening_.readyNs = since(t);
            openFailure_ = std::move(why);
            open_ = true;
            opened_.notify_all();
            l.unlock();
            openCells();
        });
        // Beside the session's opening and then beside the pictures, in the order the loop takes a fresh ring. A picture
        // that comes before its surface's turn imports it itself.
        importer_ = std::thread([this] {
            if (!host_->opened().empty()) return;
            for (Slot& s : slots) {
                if (leaving_) return;
                import(s);
            }
        });
        return {};
    }
    std::string opened() override {
        std::unique_lock l(openM_);
        opened_.wait(l, [&] { return open_; });
        return openFailure_;
    }
    bool ready() const override {
        std::lock_guard l(openM_);
        return open_;
    }
    std::string refused() const override {
        std::lock_guard l(openM_);
        return openFailure_.empty() ? cellsFailure_ : openFailure_;
    }
    LoopEncoderOpening opening() const override {
        std::lock_guard l(openM_);
        return open_ ? opening_ : LoopEncoderOpening{};
    }

    // One sink at a time. The first stream runs on the session as opened; a later one resets it, so that its first
    // picture is a key frame and nothing refers back.
    std::string begin() {
        std::lock_guard l(m_);
        if (busy_) return "the encoder serves another sink";
        if (broken_) return "an earlier stream of this encoder failed";
        if (used_) {
            if (std::string why = opened(); !why.empty()) return why;  // the earlier stream may have ended before that
            Current c(cuda_);
            for (Session& s : sessions_) {
                if (!std::exchange(s.used, false)) continue;
                if (std::string why = restart(s); !why.empty()) return why;
            }
        }
        busy_ = used_ = true;
        return {};
    }
    // `failed`: the encoder itself refused something. What a file or a job did wrong leaves the session as it was.
    void end(bool failed) {
        std::lock_guard l(m_);
        busy_ = false;
        broken_ |= failed;
    }

    // Has the sessions for so many cells open, on the opening thread. They delay a daemon's first video, and one whose
    // pictures all move everywhere never needs them (CellRule::leans).
    void openCellsSoon(size_t cells) {
        std::lock_guard l(openM_);
        cellsAsked_ = std::max(cellsAsked_, cells);
        opened_.notify_all();
    }
    // Waits for them. Empty, or why there are none: then no later stream has them either.
    std::string cellsOpened(size_t cells, uint64_t* ns) {
        openCellsSoon(cells);
        std::unique_lock l(openM_);
        opened_.wait(l, [&] { return cellsOpen_ >= cells || !cellsFailure_.empty(); });
        *ns = cellsNs_;
        return cellsFailure_;
    }
    // Gives the cells of a part to sessions, the tallest to the largest, before its key frame, quantised `finer`. Pictures of
    // the part before may still be with them.
    std::string seat(Seats& seats, uint32_t finer) {
        Current c(cuda_);
        const std::vector<HevcCell>& cells = *seats.cells;
        std::vector<uint8_t> order(cells.size());
        std::iota(order.begin(), order.end(), uint8_t(0));
        std::ranges::stable_sort(order, std::greater(), [&](uint8_t i) { return cells[i].height; });
        seats.session.resize(cells.size());
        for (size_t i = 0; i < order.size(); ++i) {
            Session& e = sessions_[i + 1];
            const HevcCell& to = cells[order[i]];
            seats.session[order[i]] = uint8_t(i + 1);
            e.at = to;
            e.init.encodeWidth = e.init.darWidth = to.width;
            e.init.encodeHeight = e.init.darHeight = to.height;
            quantise(e, finer);
            if (std::string why = restart(e); !why.empty()) return why;
        }
        return {};
    }

    // Before a part of whole pictures, as seat() before one of cells. A key frame alone doesn't free a part from what its
    // session coded before, and with two encoders another part comes before it from one run to the next: its bytes, and those
    // of the file, were not the same each time.
    std::string fresh(uint32_t finer) {
        Current c(cuda_);
        quantise(sessions_[0], finer);
        return restart(sessions_[0]);
    }

    // Queues picture `frame`, the surface's contents, with the sessions of `which`: a bit for each, the whole picture's
    // the lowest. Those of `fine` quantise it finer. Empty, or why it was refused: then nothing of the encoder's holds the
    // surface, or it is lost.
    std::string submit(Slot& s, uint64_t frame, bool key, uint32_t which, uint32_t fine) {
        Current c(cuda_);
        bool any = false;
        for (size_t i = 0; i < sessions_.size(); ++i) {
            if (!(which >> i & 1)) continue;
            Session& e = sessions_[i];
            std::string why;
            const uint32_t by = fine >> i & 1 ? finer() : 0;
            if (e.finer != by) {  // the session goes on: what it coded stays its reference
                quantise(e, by);
                why = reconfigure(e, false);
            }
            if (why.empty()) why = submit(e, s, s.places[i], frame, key);
            if (!why.empty()) {
                s.lost |= any;
                return why;
            }
            any = true;
        }
        return {};
    }
    // Waits for a queued picture's bitstreams, one for each session of `which` into its place of `out`, and lets go of
    // its input.
    std::string collect(Slot& s, uint32_t which, std::vector<std::vector<uint8_t>>& out) {
        Current c(cuda_);
        std::string first;
        for (size_t i = 0; i < sessions_.size(); ++i) {
            out[i].clear();
            if (!(which >> i & 1)) continue;
            std::string why = collect(sessions_[i], s, s.places[i], out[i]);
            if (first.empty()) first = std::move(why);
        }
        return first;
    }

    uint64_t slotsNs = 0;     // the committer's own: opening the slots and making buffers, over the encoder's life
    std::vector<Slot> slots;  // their number and surfaces are fixed from open()
    // Read only after opened():
    uint32_t interval = 0;  // frames between key frames
    std::string noRepeats;  // why the writer refuses the session's parameter sets; empty: it takes them
    std::span<const uint8_t> wholeSets() const { return sessions_[0].sets; }
    const CellLimits limits;  // none: whole pictures alone
    bool repeats() const { return o_.repeats && noRepeats.empty(); }
    uint32_t finer() const { return quantizer(o_.qp, o_.format).finer; }

private:
    // How much finer than the stream's constant quantiser the next pictures are, from the next change of the session's settings on.
    void quantise(Session& e, uint32_t finer) const {
        e.finer = finer;
        const uint32_t all = quantizer(o_.qp, o_.format).qp, qp = all - std::min(finer, all);
        e.config.presetCfg.rcParams.constQP = {qp, qp, qp};
    }
    // With the session's size as it is now: its next picture is a key frame, and nothing refers back.
    std::string restart(Session& e) { return reconfigure(e, true); }
    // Without a reset what the session coded stays its reference.
    std::string reconfigure(Session& e, bool reset) {
        NV_ENC_RECONFIGURE_PARAMS r{NV_ENC_RECONFIGURE_PARAMS_VER};
        r.reInitEncodeParams = e.init;
        r.resetEncoder = r.forceIDR = reset;
        return nv(e, "nvEncReconfigureEncoder", fl_.nvEncReconfigureEncoder(e.enc, &r));
    }
    // For a trial whose arms draw wrong pictures: PLD_ENCODE_DUMP=FILE writes the surfaces of the pictures from PLD_ENCODE_FROM on,
    // as many as PLD_ENCODE_PICTURES says, one after another; PLD_ENCODE_SAME=FILE has every picture coded from those, in turns, in
    // the place of its own surface. All arms then give the encoder the same work and the card's memory the same reading.
    static uint32_t asked(const char* name) {
        const char* v = std::getenv(name);
        return v ? uint32_t(std::strtoul(v, nullptr, 10)) : 0;
    }
    std::string trial(const Slot& s) {
        const uint32_t n = asked("PLD_ENCODE_PICTURES");
        if (const char* path = std::getenv("PLD_ENCODE_DUMP")) {
            const uint32_t k = dumped_++, from = asked("PLD_ENCODE_FROM");
            if (k < from || k >= from + n) return {};
            std::vector<uint8_t> bytes(surfaceBytes());
            if (std::string why = cuda_.check("cuMemcpyDtoH", cuda_.f->cuMemcpyDtoH(bytes.data(), s.at, bytes.size())); !why.empty()) return why;
            std::ofstream out(path, std::ios::binary | std::ios::app);
            out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
            return out ? std::string() : std::string(path) + ": not written";
        }
        const char* path = std::getenv("PLD_ENCODE_SAME");
        if (!path || !same_.empty()) return {};
        std::ifstream in(path, std::ios::binary);
        std::vector<uint8_t> bytes(surfaceBytes());
        // Each twice: a session that reads surfaces has one mapped once at a time, and as many as the ring has may wait.
        const uint32_t all = std::max(2 * n, uint32_t(slots.size() + n - 1) / std::max(n, 1u) * n);
        for (uint32_t i = 0; i < all; ++i) {
            if (i && i % n == 0) in.clear(), in.seekg(0);
            if (!in.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size()))) return std::string(path) + ": fewer pictures than asked for";
            Slot& to = same_.emplace_back();
            if (std::string why = cuda_.check("cuMemAlloc", cuda_.f->cuMemAlloc(&to.at, bytes.size())); !why.empty()) return why;
            if (std::string why = cuda_.check("cuMemcpyHtoD", cuda_.f->cuMemcpyHtoD(to.at, bytes.data(), bytes.size())); !why.empty()) return why;
        }
        return {};
    }
    std::string submit(Session& e, Slot& own_, Slot::Place& at, uint64_t frame, bool key) {
        if (std::string why = import(own_); !why.empty()) return why;
        if (std::string why = trial(own_); !why.empty()) return why;
        Slot& s = same_.empty() ? own_ : same_[size_t(shown_++ % same_.size())];
        const bool own = e.cell || e.blocks;
        if (!own && !s.registered) {  // its first picture there
            const auto t = Clock::now();
            if (std::string why = enlist(e, {.at = s.at}, e.most, s.registered); !why.empty()) return why;
            slotsNs += since(t);
        }
        if (own)
            if (std::string why = takeInput(e, at); !why.empty()) return why;
        std::string failed = takeBuffer(e, at);
        if (failed.empty() && own) failed = copyIn(e, s, at);
        NV_ENC_MAP_INPUT_RESOURCE m{NV_ENC_MAP_INPUT_RESOURCE_VER};
        m.registeredResource = own ? e.inputs[size_t(at.input)].registered : s.registered;
        if (failed.empty()) failed = nv(e, "nvEncMapInputResource", fl_.nvEncMapInputResource(e.enc, &m));
        if (!failed.empty()) {
            giveBack(e, at);
            return failed;
        }
        at.mapped = m.mappedResource;
        NV_ENC_PIC_PARAMS p{NV_ENC_PIC_PARAMS_VER};
        p.inputBuffer = m.mappedResource;
        p.bufferFmt = samplesOf(o_.format);
        p.inputWidth = e.at.width;
        p.inputHeight = e.at.height;
        p.inputPitch = rowOf(e);
        p.outputBitstream = at.bitstream;
        p.pictureStruct = NV_ENC_PIC_STRUCT_FRAME;
        p.inputTimeStamp = frame;
        if (key) p.encodePicFlags = NV_ENC_PIC_FLAG_FORCEIDR | NV_ENC_PIC_FLAG_OUTPUT_SPSPPS;
        if (e.cell) p.codecPicParams.hevcPicParams.constrainedFrame = 1;
        e.used = true;
        std::string why = nv(e, "nvEncEncodePicture", fl_.nvEncEncodePicture(e.enc, &p));
        if (!why.empty()) {
            if (unmap(e, own_, at).empty()) giveBack(e, at);
        }
        return why;
    }
    std::vector<Slot> same_;                // PLD_ENCODE_SAME's, which end with the process
    uint32_t dumped_ = 0, shown_ = 0;
    std::string collect(Session& e, Slot& s, Slot::Place& at, std::vector<uint8_t>& out) {
        NV_ENC_LOCK_BITSTREAM b{NV_ENC_LOCK_BITSTREAM_VER};
        b.outputBitstream = at.bitstream;
        std::string why = nv(e, "nvEncLockBitstream", fl_.nvEncLockBitstream(e.enc, &b));
        if (!why.empty()) {
            s.lost = true;
            return why;
        }
        const auto* p = static_cast<const uint8_t*>(b.bitstreamBufferPtr);
        out.assign(p, p + b.bitstreamSizeInBytes);
        why = nv(e, "nvEncUnlockBitstream", fl_.nvEncUnlockBitstream(e.enc, at.bitstream));
        const std::string freed = unmap(e, s, at);
        if (why.empty() && freed.empty()) giveBack(e, at);
        return why.empty() ? freed : why;
    }
    // A picture's bitstream buffer: one that an earlier picture is done with, or a new one. Making one takes the driver
    // most of a millisecond, longer than a picture at 1080p, so a stream makes as many as pictures wait at once and not
    // one for each surface.
    std::string takeBuffer(Session& e, Slot::Place& at) {
        {
            std::lock_guard l(buffersM_);
            if (!e.free.empty()) {
                at.bitstream = e.free.back();
                e.free.pop_back();
                return {};
            }
        }
        const auto t = Clock::now();
        NV_ENC_CREATE_BITSTREAM_BUFFER b{NV_ENC_CREATE_BITSTREAM_BUFFER_VER};
        std::string why = nv(e, "nvEncCreateBitstreamBuffer", fl_.nvEncCreateBitstreamBuffer(e.enc, &b));
        slotsNs += since(t);
        if (!why.empty()) return why;
        e.buffers.push_back(at.bitstream = b.bitstreamBuffer);
        return {};
    }
    // A session's input: one that an earlier picture is done with, a new one, or the next to come back.
    std::string takeInput(Session& e, Slot::Place& at) {
        {
            std::unique_lock l(buffersM_);
            if (e.freeInputs.empty() && e.inputs.size() >= inputs(e.cell, e.most, o_.format.height) &&
                !given_.wait_for(l, kDrainBound, [&] { return !e.freeInputs.empty(); }))
                return "no input came back from the encoder for 10 s";
            if (!e.freeInputs.empty()) {
                at.input = e.freeInputs.back();
                e.freeInputs.pop_back();
                return {};
            }
        }
        const auto t = Clock::now();
        const std::string why = addInput(e);
        slotsNs += since(t);
        if (why.empty()) {
            at.input = int32_t(e.inputs.size()) - 1;
            return {};
        }
        // A full card: those it has are enough, and pictures wait for them.
        std::unique_lock l(buffersM_);
        if (!given_.wait_for(l, kDrainBound, [&] { return !e.freeInputs.empty(); })) return why;
        at.input = e.freeInputs.back();
        e.freeInputs.pop_back();
        return {};
    }
    std::string addInput(Session& e) {
        Input in;
        uint32_t rows = e.most;
        std::string why;
        if (e.blocks) {
            rows = std::max(rows, kBlocksRows);
            CUDA_ARRAY3D_DESCRIPTOR a{};
            a.Width = wide(e);
            a.Height = rows;
            a.Format = o_.format.bits == 10 ? CU_AD_FORMAT_P016 : CU_AD_FORMAT_NV12;
            a.NumChannels = 3;
            a.Flags = CUDA_ARRAY3D_SURFACE_LDST | CUDA_ARRAY3D_VIDEO_ENCODE_DECODE;
            why = cuda_.check("cuArray3DCreate", cuda_.f->cuArray3DCreate(&in.blocks, &a));
        } else {
            why = cuda_.check("cuMemAlloc", cuda_.f->cuMemAlloc(&in.at, size_t(pitchOf(o_.format)) * rows * 3 / 2));
        }
        if (!why.empty()) return why;
        why = enlist(e, in, rows, in.registered);
        if (why.empty()) e.inputs.push_back(in);
        else free(in);
        return why;
    }
    void free(const Input& in) const {
        if (in.blocks) cuda_.f->cuArrayDestroy(in.blocks);
        if (in.at) cuda_.f->cuMemFree(in.at);
    }
    // Has the card copy a session's part of the surface to its input, before the encoder reads that: nvEncMapInputResource
    // orders the two, by the stream the session was told or the default one.
    // What an input holds beside that part, of an earlier cell or of nothing, doesn't matter: where a coding block reaches
    // past the picture, the encoder fills it itself.
    std::string copyIn(const Session& e, const Slot& s, const Slot::Place& at) {
        const uint32_t pitch = pitchOf(o_.format), sample = o_.format.bits == 10 ? 2 : 1;
        const Input& to = e.inputs[size_t(at.input)];
        const CUdeviceptr from[2] = {s.at + uint64_t(e.at.top) * pitch + e.at.left * sample,
                                     s.at + uint64_t(o_.format.height + e.at.top / 2) * pitch + e.at.left * sample};
        if (e.blocks) {
            CopyBeside::Op ops[2]{};
            for (int plane = 0; plane < 2; ++plane) {
                CopyBeside::Op& op = ops[plane];
                CUarray into = nullptr;
                if (std::string why = cuda_.check("cuArrayGetPlane", cuda_.f->cuArrayGetPlane(&into, to.blocks, plane)); !why.empty())
                    return why;
                op.from.type = CopyBeside::Operand::Type::Pointer;
                op.from.pointer.at = from[plane];
                op.from.pointer.rowLength = pitch / sample >> plane;
                op.to.type = CopyBeside::Operand::Type::Array;
                op.to.array = {into, 0, 0, 0};
                op.width = e.at.width >> plane;
                op.height = e.at.height >> plane;
                op.depth = op.sourceOrder = op.flags = 1;
            }
            return cuda_.check("cuMemcpy3DBatchAsync", cuda_.copyBeside(2, ops, 0, e.stream));
        }
        CUDA_MEMCPY2D c{};
        c.srcMemoryType = c.dstMemoryType = CU_MEMORYTYPE_DEVICE;
        c.srcPitch = c.dstPitch = pitch;
        c.WidthInBytes = size_t(e.at.width) * sample;
        for (uint32_t plane = 0; plane < 2; ++plane) {
            c.srcDevice = from[plane];
            c.dstDevice = to.at + uint64_t(plane * e.most) * pitch;
            c.Height = e.at.height >> plane;
            if (std::string why = cuda_.check("cuMemcpy2DAsync", cuda_.f->cuMemcpy2DAsync(&c, nullptr)); !why.empty()) return why;
        }
        return {};
    }
    void giveBack(Session& e, Slot::Place& at) {
        std::lock_guard l(buffersM_);
        if (at.bitstream) e.free.push_back(std::exchange(at.bitstream, nullptr));
        if (at.input >= 0) e.freeInputs.push_back(std::exchange(at.input, -1));
        given_.notify_one();
    }
    std::string unmap(Session& e, Slot& s, Slot::Place& at) {
        if (!at.mapped) return {};
        std::string why = nv(e, "nvEncUnmapInputResource", fl_.nvEncUnmapInputResource(e.enc, at.mapped));
        if (why.empty()) at.mapped = nullptr;
        else s.lost = true;
        return why;
    }
    std::string nv(const Session& e, const char* what, NVENCSTATUS r) const {
        if (r == NV_ENC_SUCCESS) return {};
        const char* last = e.enc && fl_.nvEncGetLastErrorString ? fl_.nvEncGetLastErrorString(e.enc) : nullptr;
        return std::string(what) + " failed: " + std::to_string(int(r)) + (last ? std::string(" ") + last : "");
    }

    // Once for each slot, by whoever comes first; the other waits. Empty, or why there is none.
    std::string import(Slot& s) {
        {
            std::unique_lock l(importM_);
            imported_.wait(l, [&] { return s.import != Slot::Import::Running; });
            if (s.import == Slot::Import::Done) return s.importFailure;
            s.import = Slot::Import::Running;
        }
        Current c(cuda_);
        std::string why = importSlot(s);
        std::lock_guard l(importM_);
        s.importFailure = std::move(why);
        s.import = Slot::Import::Done;
        imported_.notify_all();
        return s.importFailure;
    }

    // On the opening thread.
    std::string openRest() {
        auto t = Clock::now();
        if (std::string why = host_->opened(); !why.empty()) return why;
        opening_.hostNs = since(t);
        t = Clock::now();
        Current c(cuda_);
        if (cuda_.nvenc->NvEncodeAPICreateInstance(&fl_) != NV_ENC_SUCCESS) return "NvEncodeAPICreateInstance failed";
        std::string why = openSession(sessions_[0]);
        if (why.empty()) why = firstInput(sessions_[0]);
        interval = keyInterval(o_);
        if (why.empty()) HevcRepeats::check(sessions_[0].sets, {}, &noRepeats);
        opening_.sessionNs = since(t);
        return why;
    }

    // Behind the first session, on its thread, each once it is asked for: the first pictures are whole, and need none.
    void openCells() {
        for (size_t i = 1; i < sessions_.size(); ++i) {
            {
                std::unique_lock l(openM_);
                opened_.wait(l, [&] { return cellsAsked_ >= i || leaving_; });
                if (leaving_) return;
            }
            const auto t = Clock::now();
            std::string why = openFailure_.empty() ? openCell(sessions_[i]) : openFailure_;
            std::lock_guard l(openM_);
            cellsNs_ += since(t);
            if (why.empty()) cellsOpen_ = i;
            else cellsFailure_ = "cell " + std::to_string(i - 1) + ": " + why;
            opened_.notify_all();
            if (!cellsFailure_.empty()) return;
        }
    }
    std::string openCell(Session& e) {
        Current c(cuda_);
        if (std::string why = openSession(e); !why.empty()) return why;
        std::string why;
        const auto writer = HevcCells::create(wholeSets(), CellFit::cuts(o_.format.width), true, &why);
        if (writer) why = writer->takes(e.sets);
        // Its first input here, where a card without room for it leaves the pictures whole.
        return why.empty() ? firstInput(e) : why;
    }
    // In blocks where the driver has the copy and takes them. Else in rows, for a cell; a whole picture is then read from
    // the surface. So is one that two engines share: given blocks, the driver cuts it at a multiple of 128 rows, 640 of 1080,
    // and the engines wait for each other.
    std::string firstInput(Session& e) {
        if (cuda_.copyBeside && cuda_.f->cuArrayGetPlane && (e.cell || o_.format.height < kTellSplitFrom)) {
            e.blocks = true;
            // The copy takes a stream of its own and not the default one, so the encoder is told which to wait for.
            const bool good = cuda_.f->cuStreamCreate(&e.stream, 0) == CUDA_SUCCESS && addInput(e).empty() &&
                              fl_.nvEncSetIOCudaStreams(e.enc, &e.stream, &e.stream) == NV_ENC_SUCCESS;
            if (good) {
                e.freeInputs.push_back(0);
                return {};
            }
            for (const Input& in : e.inputs) fl_.nvEncUnregisterResource(e.enc, in.registered), free(in);
            e.inputs.clear();
            e.blocks = false;
        }
        if (!e.cell) return {};
        std::string why = addInput(e);
        if (why.empty()) e.freeInputs.push_back(0);
        return why;
    }

    std::string openSession(Session& e) {
        NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS op{NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS_VER};
        op.device = cuda_.ctx;
        op.deviceType = NV_ENC_DEVICE_TYPE_CUDA;
        op.apiVersion = NVENCAPI_VERSION;
        if (std::string why = nv(e, "nvEncOpenEncodeSessionEx", fl_.nvEncOpenEncodeSessionEx(&op, &e.enc)); !why.empty())
            return why;
        const VideoFormat& f = o_.format;
        const GUID codec = NV_ENC_CODEC_HEVC_GUID, preset = NV_ENC_PRESET_P1_GUID;
        const NV_ENC_TUNING_INFO tuning = NV_ENC_TUNING_INFO_HIGH_QUALITY;
        e.config = {};
        e.config.version = NV_ENC_PRESET_CONFIG_VER;
        e.config.presetCfg.version = NV_ENC_CONFIG_VER;
        if (std::string why = nv(e, "nvEncGetEncodePresetConfigEx",
                                 fl_.nvEncGetEncodePresetConfigEx(e.enc, codec, preset, tuning, &e.config));
            !why.empty())
            return why;
        const uint32_t gop = keyInterval(o_);
        NV_ENC_CONFIG& c = e.config.presetCfg;
        const bool ten = f.bits == 10;
        c.profileGUID = ten ? NV_ENC_HEVC_PROFILE_MAIN10_GUID : NV_ENC_HEVC_PROFILE_MAIN_GUID;
        c.gopLength = gop;
        c.frameIntervalP = 1;  // I and P only: pictures leave in the order they came
        c.rcParams.rateControlMode = NV_ENC_PARAMS_RC_CONSTQP;
        const Quantizer q = quantizer(o_.qp, o_.format);
        c.rcParams.constQP = {q.qp, q.qp, q.qp};
        c.rcParams.cbQPIndexOffset = c.rcParams.crQPIndexOffset = q.chroma;
        c.rcParams.enableLookahead = 0;
        auto& h = c.encodeCodecConfig.hevcConfig;
        h.idrPeriod = gop;
        h.repeatSPSPPS = 1;  // parameter sets before every key frame: the stream stands alone
        h.chromaFormatIDC = 1;
        h.inputBitDepth = h.outputBitDepth = ten ? NV_ENC_BIT_DEPTH_10 : NV_ENC_BIT_DEPTH_8;
        // No motion and no filter crosses a cell's edge; each picture asks for it too. The decoder filters there.
        if (e.cell) h.enableConstrainedEncoding = h.disableDeblockAcrossSliceBoundary = 1;
        const ColourTags tags = videoTags(f);
        auto& v = h.hevcVUIParameters;
        v.videoSignalTypePresentFlag = 1;
        v.videoFormat = NV_ENC_VUI_VIDEO_FORMAT_UNSPECIFIED;
        v.videoFullRangeFlag = tags.fullRange ? 1 : 0;
        v.colourDescriptionPresentFlag = 1;
        v.colourPrimaries = NV_ENC_VUI_COLOR_PRIMARIES(tags.primaries);
        v.transferCharacteristics = NV_ENC_VUI_TRANSFER_CHARACTERISTIC(tags.transfer);
        v.colourMatrix = NV_ENC_VUI_MATRIX_COEFFS(tags.matrix);
        v.chromaSampleLocationFlag = 1;
        v.chromaSampleLocationTop = v.chromaSampleLocationBot = tags.chromaLocation;
        NV_ENC_INITIALIZE_PARAMS& init = e.init;
        init = {NV_ENC_INITIALIZE_PARAMS_VER};
        init.encodeGUID = codec;
        init.presetGUID = preset;
        init.tuningInfo = tuning;
        init.encodeWidth = init.maxEncodeWidth = init.darWidth = e.at.width;
        init.encodeHeight = init.maxEncodeHeight = init.darHeight = e.at.height;
        init.frameRateNum = f.rate.num;
        init.frameRateDen = f.rate.den;
        init.enablePTD = 1;
        init.encodeConfig = &c;
        // A cell is one slice, however high it is.
        if (e.cell) init.splitEncodeMode = NV_ENC_SPLIT_DISABLE_MODE;
        else if (toldToSplit(f.height)) init.splitEncodeMode = NV_ENC_SPLIT_TWO_FORCED_MODE;
        if (std::string why = nv(e, "nvEncInitializeEncoder", fl_.nvEncInitializeEncoder(e.enc, &init)); !why.empty())
            return why;
        std::array<uint8_t, NV_MAX_SEQ_HDR_LEN> sets;
        uint32_t size = 0;
        NV_ENC_SEQUENCE_PARAM_PAYLOAD payload{NV_ENC_SEQUENCE_PARAM_PAYLOAD_VER};
        payload.inBufferSize = uint32_t(sets.size());
        payload.spsppsBuffer = sets.data();
        payload.outSPSPPSPayloadSize = &size;
        if (std::string why = nv(e, "nvEncGetSequenceParams", fl_.nvEncGetSequenceParams(e.enc, &payload)); !why.empty())
            return why;
        e.sets.assign(sets.begin(), sets.begin() + size);
        return {};
    }

    uint64_t surfaceBytes() const { return render::loop::linear_surface_bytes(o_.format.width, o_.format.height, o_.format.bits); }

    std::string makeSurface(gpu::Device& d, Slot& s, size_t i) {
        gpu::PlaneDesc plane;
        plane.kind = gpu::SlotKind::Bytes;
        plane.bytes = surfaceBytes();
        gpu::ExportableSurface x = gpu::exportableSurface(d, {plane}, "nvenc ring " + std::to_string(i));
        if (!x.surface)
            return "surface " + std::to_string(i) + " of the encoder's ring of " + std::to_string(slots.size()) +
                   " was refused" + (x.what.empty() ? " (the surface budget or the device)" : ": " + x.what);
        s.surface = std::move(x.surface);
        return {};
    }

    std::string importSlot(Slot& s) {
        const gpu::ExportedPlane p = gpu::exportFd(*s.surface, 0);
        if (p.fd < 0) return p.what;
        CUDA_EXTERNAL_MEMORY_HANDLE_DESC h{};
        h.type = CU_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD;
        h.handle.fd = p.fd;  // CUDA's once imported
        h.size = p.allocationBytes;
        h.flags = p.dedicated ? 0x1 /* CUDA_EXTERNAL_MEMORY_DEDICATED */ : 0;
        if (std::string why = cuda_.check("cuImportExternalMemory", cuda_.f->cuImportExternalMemory(&s.memory, &h));
            !why.empty()) {
            ::close(p.fd);
            return why;
        }
        CUDA_EXTERNAL_MEMORY_BUFFER_DESC b{};
        b.size = surfaceBytes();
        if (std::string why = cuda_.check("cuExternalMemoryGetMappedBuffer",
                                          cuda_.f->cuExternalMemoryGetMappedBuffer(&s.at, s.memory, &b));
            !why.empty())
            return why;
        return {};
    }

    // An input's width, and the bytes of its row as NVENC wants them. A block's rows are 64 bytes: of an input in blocks whose
    // rows end inside one, the encoder reads all but the first wrong.
    uint32_t wide(const Session& e) const { return e.blocks ? (o_.format.width + 63) / 64 * 64 : o_.format.width; }
    uint32_t rowOf(const Session& e) const { return e.blocks ? wide(e) * (o_.format.bits == 10 ? 2 : 1) : pitchOf(o_.format); }
    // An input as wide as the picture and of so many rows, with the colours' behind them, or a surface, as the session's.
    std::string enlist(const Session& e, const Input& in, uint32_t rows, NV_ENC_REGISTERED_PTR& as) {
        NV_ENC_REGISTER_RESOURCE r{NV_ENC_REGISTER_RESOURCE_VER};
        r.resourceType = in.blocks ? NV_ENC_INPUT_RESOURCE_TYPE_CUDAARRAY : NV_ENC_INPUT_RESOURCE_TYPE_CUDADEVICEPTR;
        r.resourceToRegister = in.blocks ? static_cast<void*>(in.blocks) : reinterpret_cast<void*>(in.at);
        r.width = wide(e);
        r.height = rows;
        r.pitch = rowOf(e);
        r.bufferFormat = samplesOf(o_.format);
        r.bufferUsage = NV_ENC_INPUT_IMAGE;
        std::string why = nv(e, "nvEncRegisterResource", fl_.nvEncRegisterResource(e.enc, &r));
        if (why.empty()) as = r.registeredResource;
        return why;
    }

    const LoopEncoderOptions o_;
    const std::shared_ptr<NvencHost> host_;
    const Cuda& cuda_;  // the host's, open once host_->opened() is
    NV_ENCODE_API_FUNCTION_LIST fl_{NV_ENCODE_API_FUNCTION_LIST_VER};
    std::vector<Session> sessions_;  // the whole picture's, then the cells'; their number is fixed from open()
    std::mutex m_;
    bool busy_ = false, used_ = false, broken_ = false;
    mutable std::mutex openM_;
    std::condition_variable opened_;
    bool open_ = false;  // the opening thread is done, well or not
    std::string openFailure_;
    LoopEncoderOpening opening_;  // the opening thread's until then
    size_t cellsAsked_ = 0, cellsOpen_ = 0;  // sessions for cells: that the opening thread is to open, and has opened
    std::string cellsFailure_;               // why there are no more
    uint64_t cellsNs_ = 0;
    std::mutex buffersM_;
    std::condition_variable given_;  // a session's input came back
    std::mutex importM_;
    std::condition_variable imported_;
    std::atomic<bool> leaving_ = false;
    std::thread opener_, importer_;  // use all of the above
};

class NvencLoopSink final : public LoopEncoderSink {
public:
    NvencLoopSink(std::shared_ptr<NvencLoopEncoder> e, std::shared_ptr<LoopFile> file, const LoopEncoderSinkOptions& o)
        : encoder_(std::move(e)), file_(std::move(file)), shared_(o.file != nullptr), segment_(o.segment), parts_(o.parts, o.growing),
          tap_(o.bytes), written_(o.written),
          repeats_([this](const HevcAccessUnit& u) { return putOut(u); }) {
        collector_ = std::thread([this] { collect(); });
    }
    ~NvencLoopSink() override { finish(); }

    std::uint32_t ring() const override { return encoder_->ring(); }
    std::shared_ptr<gpu::Surface> surface(std::uint32_t i) override { return encoder_->slots.at(i).surface; }
    std::array<std::uint32_t, 2> pictureSize() const override {
        return {encoder_->format().width, encoder_->format().height};
    }
    void onRelease(std::function<void(std::uint32_t)> wake) override {
        std::lock_guard l(m_);
        wake_ = std::move(wake);
    }

    void commit(const render::loop::Output& o) override {
        std::string why;
        {
            std::lock_guard l(m_);
            if (o.position != next_ && failure_.empty())
                failure_ = "position " + std::to_string(o.position) + " was committed where " + std::to_string(next_) +
                           " was next";
            else if (o.surface < 0 || size_t(o.surface) >= encoder_->slots.size())
                failure_ = "position " + std::to_string(o.position) + " came with no surface of the encoder's ring";
            // The engine gave the surface as its frame was released, if the frame wrote it. Until then the encoder may not
            // read it (export.h).
            else if (encoder_->slots[size_t(o.surface)].surface->state() != gpu::SurfaceState::ConsumerHeld)
                failure_ = "position " + std::to_string(o.position) +
                           " came with a surface its frame did not write (does its graph have an engine.out.surface root, or engine.out.surface10 for 10 bits?)";
            else if (const auto all = parts_.frames(); all && o.count > *all - next_)
                failure_ = "position " + std::to_string(o.position) + " runs past the last part's end, " + std::to_string(*all);
            next_ += o.count;
            if (finishing_ || !failure_.empty()) why = "refused";
        }
        if (o.surface < 0 || size_t(o.surface) >= encoder_->slots.size()) return;
        const uint32_t index = uint32_t(o.surface);
        if (why.empty() && !begun_) why = begin();
        if (!why.empty()) return release(index);  // before anything the session's opening writes is read
        // One picture with its repeats; more only for a run over a cut or past the writer's reach, or without repeats.
        const uint32_t most = encoder_->repeats() ? kReach : 1;
        for (uint32_t at = 0, n = 0; at < o.count; at += n) {
            const uint32_t first = o.position + at;
            const auto [end, cut] = parts_.of(first);
            n = std::min({o.count - at, most, end - first});
            Queued q{index, first, n, 0, at != 0, at + n == o.count, first + n == end};
            const bool key = !any_ || cut || first - key_ >= encoder_->interval || first + n - last_ > kReach ||
                             (rule_ && rule_->restarts());
            // Frames whose keys differ and whose pictures don't: only their rows can tell.
            // (A trial whose pictures are PLD_ENCODE_SAME's asks nothing: its arms' own, which are wrong, would be equal at other places.)
            static const bool same = std::getenv("PLD_ENCODE_SAME") != nullptr;
            if (!same && !at && !key && encoder_->repeats() && shows(o)) {
                q.still = rests(n);
                if (!q.still) {
                    hold(q);
                    continue;
                }
            }
            if (key) key_ = first;
            last_ = first;
            any_ = true;
            shownRows_ = o.rows;
            if (!rule_) {
                encode(q, key, nullptr, 0);
                continue;
            }
            rule_->add(q, o.rows, key, q.ends, planned_);
            if (leant_ <= 2)  // the halves', until cells speak
                if (const uint32_t cells = rule_->leans(); cells > leant_) encoder_->openCellsSoon(leant_ = cells);
            encodePlanned();
        }
    }

    bool drain() override {
        std::unique_lock l(m_);
        const uint64_t before = released_;
        // What the choice of cells holds back stays: it is a quarter of the ring at most, so another surface is always the
        // encoder's or on its way, and to choose early here would let the load choose.
        if (!freed_.wait_for(l, kDrainBound, [&] { return released_ != before || queue_.empty(); })) {
            std::fprintf(stderr, "palladiond: the encoder gave no surface back for 10 s: %zu pictures queued, %u of them with it; its collecting thread is at: %s\n",
                         queue_.size(), unsigned(encoding_), at_.load());
            return false;
        }
        return released_ != before;
    }

    std::uint32_t finish() override {
        {
            std::lock_guard l(m_);
            if (finished_) return uint32_t(stats_.frames);
        }
        if (rule_) decide();
        {
            std::lock_guard l(m_);
            finishing_ = true;
            work_.notify_one();
        }
        if (collector_.joinable()) collector_.join();  // everything queued is collected first
        if (file_) file_->end(segment_, failure());
        std::lock_guard l(m_);
        // A job stopped before its first picture leaves the muxer nothing to make a file of, which is no failure. A shared
        // file's failure is the caller's to ask for: this stream may be good.
        if (file_ && !shared_ && next_ && failure_.empty()) failure_ = file_->failure();
        finished_ = true;
        encoder_->end(encoderFailed_);
        return uint32_t(stats_.frames);
    }

    std::string failure() const override {
        std::lock_guard l(m_);
        return failure_;
    }
    LoopEncoderStats stats() const override {
        std::lock_guard l(m_);
        return stats_;
    }
    void addPart(uint32_t frames) override { parts_.add(frames); }

private:
    struct Queued {
        uint32_t index = 0;             // the slot
        uint32_t first = 0, count = 1;  // the frames its picture stands for
        uint32_t which = 0;             // the encoder's sessions that have it
        bool again = false;             // an earlier picture is of the same surface
        bool last = true;               // the surface goes back once this picture's bitstream is here
        bool ends = false;              // its part
        bool still = false;             // it shows what the one before does, to be coded finer
        bool equal = false;             // no picture for the encoder, and no surface: `count` more of the one before
        std::shared_ptr<const Seats> seats;  // a picture of cells: its part's
    };

    // Whether a commit shows what the last picture does.
    bool shows(const render::loop::Output& o) const {
        return o.rows && shownRows_ && *o.rows == *shownRows_;
    }
    // Whether so many frames count as standing: a fifth of a second or more.
    bool stands(uint64_t frames) const {
        const VideoFormat& f = encoder_->format();
        return frames * 5 * f.rate.den >= f.rate.num;
    }
    // Whether the last picture, or a cell of it, is to be coded once more, finer, now that it stands for `n` frames more.
    // Not while the choice of cells holds it: it takes them for its own.
    bool rests(uint32_t n) {
        if (rule_ && rule_->newest()) return false;
        bool due = false;
        for (const Shown& c : shown_) due |= c.coarse && stands(c.frames + n);
        if (!due)
            for (Shown& c : shown_) c.frames += n;
        return due;
    }
    // The last picture stands for these frames too, and their own surface is free at once. The committer's own.
    void hold(Queued q) {
        if (q.last) release(q.index);  // else a later part of the same run is a key frame made from it
        q.equal = true;
        Queued* before = rule_ ? rule_->newest() : nullptr;
        {
            std::lock_guard l(m_);
            ++stats_.equal;
            if (!before) {
                queue_.push_back(q);
                work_.notify_one();
                return;
            }
        }
        before->count += q.count;
        before->ends = q.ends;
        if (q.ends) decide();
    }

    // The committer's own, with every picture in order: gives one to the encoder. Whatever becomes of it, its surface
    // comes back with the last picture of its commit.
    void encode(Queued q, bool key, const CellRule<Queued>::Cells& cells, uint32_t changed, bool halves = false) {
        // A slot has one picture with the encoder at a time; and a surface must not go back while the encoder reads it.
        bool ok = q.again ? collected() : true;
        if (!q.again) {
            std::lock_guard l(m_);
            ok = failure_.empty();
        }
        if (!ok) {
            if (q.last) release(q.index);
            return;
        }
        const auto t = Clock::now();
        const uint64_t cpu = threadCpu();
        std::string why;
        uint64_t moving = 0;
        // Finer is what is looked at for longest: a key frame's picture, which stays wherever nothing moves in its part, and one
        // that stands for a fifth of a second or more, as far as is known now: by its commit, and by equal ones that came while
        // the choice of cells held it. A cell that has come to rest while others move is coded once more for it, and so is a
        // picture that turns out to stand.
        const uint32_t finer = encoder_->finer();
        const bool stand = key || q.still || stands(q.count);
        if (key) shown_.assign(cells ? cells->size() : 1, {});
        uint32_t fine = 0, rested = 0;  // cells
        for (size_t i = 0; i < shown_.size(); ++i) {
            Shown& c = shown_[i];
            const bool moved = !cells || changed >> i & 1;
            c.frames = moved ? q.count : c.frames + q.count;
            if (moved) c.coarse = finer && !stand;
            else if (c.coarse && stands(c.frames)) c.coarse = false, rested |= 1u << i;
            if (moved ? stand : rested >> i & 1) fine |= 1u << i;
        }
        changed |= rested;
        if (cells && key) {
            auto seats = std::make_shared<Seats>(Seats{cells, {}});
            why = encoder_->seat(*seats, finer);
            seats_ = std::move(seats);
            moving = since(t);
        } else if (key) {
            why = encoder_->fresh(finer);
        }
        q.which = cells ? 0 : 1;
        uint32_t finely = cells ? 0 : fine;  // sessions
        if (cells) q.seats = seats_;
        for (size_t i = 0; cells && i < cells->size(); ++i)
            q.which |= (changed >> i & 1) << seats_->session[i], finely |= (fine >> i & 1) << seats_->session[i];
        if (why.empty()) why = encoder_->submit(encoder_->slots[q.index], q.first, key, q.which, finely);
        {
            std::lock_guard l(m_);
            stats_.submitNs += since(t);
            stats_.submitCpuNs += threadCpu() - cpu;
            stats_.slotsNs = encoder_->slotsNs - slotsBefore_;
            if (why.empty()) {
                stats_.inHalves += cells && halves;
                stats_.inCells += cells && !halves;
                stats_.cells += halves ? 0 : uint32_t(std::popcount(changed));
                stats_.rested += uint32_t(std::popcount(rested));
                stats_.cellsMoveNs += moving;
                queue_.push_back(q);
                stats_.mostQueued = std::max(stats_.mostQueued, ++encoding_);
                work_.notify_one();
                return;
            }
            encoderFailed_ = true;
            if (failure_.empty()) failure_ = "position " + std::to_string(q.first) + ": " + why;
        }
        if (q.last) release(q.index);  // the encoder holds nothing of it, or the slot is lost
    }

    void decide() {
        rule_->decide(planned_);
        encodePlanned();
    }
    void encodePlanned() {
        for (const auto& p : planned_) {
            const bool cells = p.cells && cellsOpen(p.cells->size());
            encode(p.picture, p.key, cells ? p.cells : nullptr, cells ? p.changed : 0, p.halves);
        }
        planned_.clear();
        if (cellsRefused_) rule_->refuse();
    }
    // Waits for the sessions of so many cells: a file must not depend on how soon they open. Without them the rest of the
    // stream is whole: a part's first picture, a key frame, finds that out.
    bool cellsOpen(size_t cells) {
        if (cells <= cellsOpen_ || cellsRefused_) return !cellsRefused_;
        const auto t = Clock::now();
        uint64_t ns = 0;
        const std::string why = encoder_->cellsOpened(cells, &ns);
        if (why.empty()) cellsOpen_ = cells;
        else cellsRefused_ = true;
        std::lock_guard l(m_);
        stats_.cellsRefused = why;
        stats_.cellsWaitNs += since(t);
        stats_.cellsOpenNs = ns;
        return why.empty();
    }

    // Before the first picture: the session may still be opening. Empty, or why it is none.
    std::string begin() {
        const auto t = Clock::now();
        std::string why = encoder_->opened();
        std::string noCells;
        if (why.empty() && encoder_->limits.most) {
            const VideoFormat& f = encoder_->format();
            cells_ = HevcCells::create(encoder_->wholeSets(), CellFit::cuts(f.width), true, &noCells);
            // Where no cells are chosen the pictures are whole and not in halves: the lower half drifted from its frames in some
            // videos (docs/doperpowers/plans/2026-12-25-c12-n4-cells.md, "A finish with grain"). output_check.py shows it.
            if (cells_) rule_.emplace(f.width, f.height, encoder_->limits.most, ahead(encoder_->ring()), encoder_->limits.under, false);
        }
        begun_ = why.empty();
        std::lock_guard l(m_);
        stats_.openWaitNs = since(t);
        stats_.cellsRefused = noCells;
        if (why.empty()) {
            stats_.repeatsRefused = encoder_->noRepeats;
            slotsBefore_ = encoder_->slotsNs;
        } else {
            encoderFailed_ = true;
            if (failure_.empty()) failure_ = "the encoder did not open: " + why;
        }
        return why;
    }

    // Waits until the encoder holds nothing. False once the stream has failed.
    bool collected() {
        std::unique_lock l(m_);
        freed_.wait(l, [&] { return queue_.empty(); });
        return failure_.empty();
    }

    // The collecting thread: one bitstream after another, in the order they were submitted. After a failure it still
    // collects what is queued, so that every surface comes back, and writes nothing more.
    void collect() {
        std::vector<std::vector<uint8_t>> parts(1 + encoder_->limits.most);
        std::vector<uint8_t> told;
        bool open = false;  // the writer's part
        for (;;) {
            Queued q;
            at_ = "waiting for a picture";
            {
                std::unique_lock l(m_);
                work_.wait(l, [&] { return !queue_.empty() || finishing_; });
                if (!queue_.empty()) q = queue_.front();
                else if (!failure_.empty() || !stats_.coded) break;
                else q.count = 0;
            }
            if (!q.count) {  // the last run's repeats
                const bool ok = !open || repeats_.endPart();
                std::lock_guard l(m_);
                if (!ok) fail();
                break;
            }
            if (q.equal) {
                bool good = false;
                {
                    std::lock_guard l(m_);
                    queue_.pop_front();
                    good = failure_.empty();
                }
                freed_.notify_all();
                if (!good) continue;
                at_ = "writing the file";
                const auto t = Clock::now();
                bool ok = repeats_.more(q.count);
                if (ok && q.ends) ok = repeats_.endPart(), open = false;
                if (ok && q.ends) partWritten();
                std::lock_guard l(m_);
                stats_.writeNs += since(t);
                if (!ok) fail();
                continue;
            }
            auto t = Clock::now();
            at_ = "the encoder's bitstream";
            std::string why = encoder_->collect(encoder_->slots[q.index], q.which, parts);
            const uint64_t waited = since(t);
            if (!why.empty()) {  // known before the loop hears of the surface
                std::lock_guard l(m_);
                encoderFailed_ = true;
                if (failure_.empty()) failure_ = why;
            }
            at_ = "giving the surface back";
            if (q.last) release(q.index);  // the bitstream is back and the input unmapped
            bool write = false;
            {
                std::lock_guard l(m_);
                queue_.pop_front();
                --encoding_;
                stats_.waitNs += waited;
                write = failure_.empty();
                stats_.coded += write;
            }
            freed_.notify_all();
            if (!write) continue;
            at_ = "writing the file";
            t = Clock::now();
            std::span<const uint8_t> whole = cells_ ? joined(q, parts) : std::span<const uint8_t>(parts[0]);
            if (withDisplayMessages(encoder_->format().output, whole, told)) whole = told;
            bool ok = !cells_ || !whole.empty();
            if (!ok) {
            } else if (encoder_->repeats()) {
                if (!std::exchange(open, true)) ok = repeats_.beginPart();
                ok = ok && repeats_.frame(whole, q.count - 1);
                if (ok && q.ends) ok = repeats_.endPart(), open = false;
            } else {  // the encoder's own bytes, which the writer might refuse
                ok = putOut({{&whole, 1}, whole.size()});
            }
            if (ok && q.ends) partWritten();
            std::lock_guard l(m_);
            stats_.writeNs += since(t);
            if (!ok) fail();
        }
        std::lock_guard l(m_);
        stats_.collectCpuNs = threadCpu();
    }

    void partWritten() {
        if (written_) written_(writing_);
        ++writing_;
    }

    // One access unit of the encoder's bitstreams. On the collecting thread.
    std::span<const uint8_t> joined(const Queued& q, const std::vector<std::vector<uint8_t>>& parts) {
        if (!q.seats) return cells_->whole(parts[0]);
        std::vector<std::span<const uint8_t>> each;
        for (const uint8_t session : q.seats->session) each.push_back(parts[session]);
        return cells_->picture(*q.seats->cells, each);
    }

    // The writer's output: the encoder's picture, or a repeat. On the collecting thread, m_ not held.
    bool putOut(const HevcAccessUnit& unit) {
        std::vector<uint8_t> bytes;
        bytes.reserve(unit.bytes);
        unit.appendTo(bytes);
        if (tap_) tap_(writing_, bytes);
        const bool ok = !file_ || file_->write(segment_, std::move(bytes));
        std::lock_guard l(m_);
        if (ok) ++stats_.frames, stats_.bitstreamBytes += unit.bytes;
        else if (failure_.empty()) failure_ = file_->failure();
        return ok;
    }
    // Under m_: the writer refused something, unless the muxer did.
    void fail() {
        if (!failure_.empty()) return;
        failure_ = cells_ && !cells_->error().empty() ? "the cells' writer: " + cells_->error()
                                                      : "the repeat pictures' writer: " + repeats_.error();
    }

    // The surface first, then the ring's wake: an attempt that takes it finds it free. A lost slot stays out of the ring.
    void release(uint32_t index) {
        if (encoder_->slots[index].lost) return;
        encoder_->slots[index].surface->released();
        std::function<void(std::uint32_t)> wake;
        {
            std::lock_guard l(m_);
            ++released_;
            wake = wake_;
        }
        freed_.notify_all();
        if (wake) wake(index);
    }

    const std::shared_ptr<NvencLoopEncoder> encoder_;
    const std::shared_ptr<LoopFile> file_;
    const bool shared_;
    const uint32_t segment_;
    LoopParts parts_;
    const std::function<void(uint32_t, std::span<const uint8_t>)> tap_;
    const std::function<void(uint32_t)> written_;
    mutable std::mutex m_;
    std::condition_variable work_, freed_;
    std::function<void(std::uint32_t)> wake_;
    std::deque<Queued> queue_;  // pictures with the encoder and frames equal to one of them, oldest first
    uint32_t encoding_ = 0;     // of them, pictures
    uint32_t next_ = 0;
    uint32_t key_ = 0, last_ = 0;  // the first frames of the last key picture and of the last picture; the committer's own
    std::shared_ptr<const render::loop::RowHashes> shownRows_;  // the last picture's; the committer's own
    uint32_t writing_ = 0;         // the collecting thread's own: the part it is in
    uint64_t slotsBefore_ = 0;     // the committer's own
    // The committer's own too: the choice of cells, what it has let go for the encoder, and the sessions of the part's.
    std::optional<CellRule<Queued>> rule_;
    std::vector<CellRule<Queued>::Planned> planned_;
    std::shared_ptr<const Seats> seats_;
    // What each cell of the part shows, or the whole picture: for how many frames so far, and whether finer would be better.
    struct Shown {
        uint64_t frames = 0;
        bool coarse = false;
    };
    std::vector<Shown> shown_;
    uint32_t leant_ = 0;  // the cells that sessions were asked for
    bool cellsRefused_ = false;
    size_t cellsOpen_ = 0;
    std::unique_ptr<HevcCells> cells_;  // made by the committer before the first picture, then the collecting thread's
    bool begun_ = false, any_ = false;  // the committer's own: the encoder is open; there was a picture
    HevcRepeats repeats_;          // the collecting thread's
    uint64_t released_ = 0;
    std::atomic<const char*> at_ = "nothing";  // what the collecting thread does, for a drain that runs out
    bool finishing_ = false, finished_ = false, encoderFailed_ = false;
    std::string failure_;
    LoopEncoderStats stats_;
    std::thread collector_;  // last: it uses all of the above
};

}  // namespace

std::string streamSettings(const LoopEncoderOptions& o) {
    const CellLimits cells = cellLimits(o);
    const Quantizer q = quantizer(o.qp, o.format);
    return "loop/3 nvenc hevc p1 hq qp " + std::to_string(q.qp) + (q.chroma ? " chroma " + std::to_string(q.chroma) : "") +
           (q.finer ? " finer/2 " + std::to_string(q.finer) : "") +
           " key " + std::to_string(keyInterval(o)) +
           (o.format.bits == 10 ? " main10 left" : "") + outputSettings(o.format) + (o.repeats ? " repeats" : " every") +
           (toldToSplit(o.format.height) ? " split" : "") +
           (cells.most ? " cells/4 " + std::to_string(cells.most) + " under " + std::to_string(cells.under) + " ahead " +
                             std::to_string(ahead(std::max(o.ring, 1u)))
                       : "");
}

std::shared_ptr<LoopEncoderHost> createLoopEncoderHost(gpu::Device& d, std::string* error) {
    const gpu::ExportFacts facts = gpu::exportFacts(d);
    if ((d.facts().encoderInterop & gpu::kInteropNvenc) && facts.surfaces) return std::make_shared<NvencHost>(facts.deviceUuid);
    if (error) *error = "this device hands no surface to NVENC (DeviceFacts::encoderInterop)";
    return nullptr;
}

std::shared_ptr<LoopEncoder> createLoopEncoder(gpu::Device& d, const LoopEncoderOptions& o, std::string* error) {
    std::string why = validate(o.format);
    if (why.empty())
        if (auto host = o.host ? o.host : createLoopEncoderHost(d, &why)) {
            auto e = std::make_shared<NvencLoopEncoder>(o, std::static_pointer_cast<NvencHost>(std::move(host)));
            if (why = e->open(d); why.empty()) return e;
        }
    if (error) *error = why;
    return nullptr;
}

std::shared_ptr<LoopEncoderSink> createLoopEncoderSink(std::shared_ptr<LoopEncoder> encoder,
                                                       const LoopEncoderSinkOptions& o, std::string* error) {
    auto e = std::static_pointer_cast<NvencLoopEncoder>(std::move(encoder));
    std::string why = e ? e->begin() : "no encoder";
    if (why.empty()) {
        const bool none = !o.file && o.output.empty();
        if (none && !o.bytes) why = "neither a file nor `bytes` takes the stream";
        for (const uint32_t n : o.parts)
            if (!n) why = "a part has no frames";
        std::shared_ptr<LoopFile> file = o.file;
        if (why.empty() && !file && !none) file = LoopFile::create(o.ffmpeg, e->format(), o.output, 1, &why);
        if (why.empty() && file) why = file->claim(o.segment, e->format());
        if (why.empty()) return std::make_shared<NvencLoopSink>(std::move(e), std::move(file), o);
        e->end(false);
    }
    if (error) *error = why;
    return nullptr;
}

}  // namespace palladion::media
