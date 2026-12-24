// Rewrites a file with the HEVC repeat writer, or times the writer on it.
//   pld-hevc-repeats rewrite IN.hevc COUNTS OUT.hevc [LONGEST_RUN|-] [ORDER_BITS]   COUNTS: 0,0,30,... one a frame
//   pld-hevc-repeats time IN.hevc [LONGEST_RUN|-] [ORDER_BITS]
// `time` prints the cost of an encoded picture passed on, of one with a new header, of a repeat, and of building the
// skip slice, with the bytes the writer made and the allocations for each, and the host's load beside them.
#include "palladion/media/hevc_repeats.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <new>
#include <string>
#include <vector>

using namespace palladion::media;

namespace {
std::atomic<uint64_t> gAllocations{0};
}
#if defined(__has_feature) && __has_feature(thread_sanitizer)
// ThreadSanitizer's runtime defines these itself, and the link fails on two: no allocations are counted there.
#else
void* operator new(std::size_t n) {
    gAllocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
#endif

namespace {

using Bytes = std::span<const uint8_t>;

// Access units: a new one starts at a parameter set, a delimiter, a prefix SEI or a first slice behind a slice.
std::vector<Bytes> split(Bytes b) {
    std::vector<Bytes> out;
    size_t start = 0;
    bool picture = false;
    for (size_t i = 0; i + 5 < b.size(); ++i) {
        if (b[i] || b[i + 1] || b[i + 2] != 1) continue;
        const uint8_t type = b[i + 3] >> 1 & 0x3F;
        const bool slice = type < 32, opens = slice ? (b[i + 5] & 0x80) != 0 : type <= 35 || type == 39;
        if (picture && opens) {
            const size_t at = i && !b[i - 1] ? i - 1 : i;
            out.push_back(b.subspan(start, at - start));
            start = at;
            picture = false;
        }
        picture |= slice;
        i += 2;
    }
    out.push_back(b.subspan(start));
    return out;
}

int fail(const HevcRepeats& w) {
    std::fprintf(stderr, "%s (%s)\n", w.error().c_str(), name(w.refusal()));
    return 1;
}

double seconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// The least time of several passes over the stream: without a run, with one behind the first frame, and with a long one
// behind the last.
int time(const std::vector<Bytes>& units, HevcRepeatPart part) {
    size_t written = 0;
    const auto take = [&](const HevcAccessUnit& u) {
        written += u.bytes + u.pieces.size();
        return true;
    };
    double load[1] = {-1};
    getloadavg(load, 1);
    size_t bytes = 0;
    for (const Bytes& u : units) bytes += u.size();
    std::printf("%zu frames, %.0f bytes each; load %.1f\n", units.size(), double(bytes) / double(units.size()),
                load[0]);

    struct Row {
        const char* what;
        uint32_t first, last;  // repeats of the first frame and of the last
        double best = 1e9;
        uint64_t made = 0, allocations = 0;
    };
    constexpr uint32_t kRun = 5000;
    Row rows[] = {{"passed on", 0, 0}, {"new headers", 1, 0}, {"repeats", 0, kRun}};
    HevcRepeats w(take);
    if (part.longestRun) part.longestRun = kRun;
    for (int pass = 0; pass < 30; ++pass)
        for (Row& r : rows) {
            const uint64_t before = w.stats().writtenBytes;
            const uint64_t allocations = gAllocations;
            const double start = seconds();
            if (!w.beginPart(part)) return fail(w);
            for (size_t i = 0; i < units.size(); ++i)
                if (!w.frame(units[i], i + 1 == units.size() ? r.last : i == 0 ? r.first : 0)) return fail(w);
            const double middle = seconds();
            const uint64_t made = w.stats().writtenBytes, allocated = gAllocations;
            if (!w.endPart()) return fail(w);
            const double end = seconds();
            r.best = std::min(r.best, r.last ? end - middle : middle - start);
            r.made = r.last ? w.stats().writtenBytes - made : made - before;
            r.allocations = r.last ? gAllocations - allocated : allocated - allocations;
        }
    for (const Row& r : rows) {
        const double n = r.last ? r.last : double(units.size());
        std::printf("%-12s %8.1f ns each, %6.1f bytes made each, %llu allocations in the last pass\n", r.what,
                    r.best / n * 1e9, double(r.made) / n, static_cast<unsigned long long>(r.allocations));
    }
    // A writer's first repeat builds the skip slice; the same first frames without one is the rest.
    double with = 1e9, without = 1e9;
    size_t repeat = 0;
    for (int pass = 0; pass < 30; ++pass)
        for (uint32_t n : {0u, 1u}) {
            size_t data = 0;
            HevcRepeats fresh([&](const HevcAccessUnit& u) {
                if (u.repeat) data = u.bytes;
                return true;
            });
            const double start = seconds();
            if (!fresh.beginPart(part) || !fresh.frame(units[0], n)) return fail(fresh);
            double& best = n ? with : without;
            best = std::min(best, seconds() - start);
            if (!fresh.endPart()) return fail(fresh);
            if (n) repeat = data;
        }
    std::printf("%-12s %8.1f us once; a repeat is %zu bytes (%zu written in all)\n", "skip slice",
                (with - without) * 1e6, repeat, written);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    const int options = mode == "rewrite" ? 5 : 3;
    if ((mode != "rewrite" && mode != "time") || argc < options) {
        std::fprintf(stderr, "usage: %s rewrite IN.hevc COUNTS OUT.hevc [LONGEST_RUN|-] [ORDER_BITS]\n"
                             "       %s time IN.hevc [LONGEST_RUN|-] [ORDER_BITS]\n", argv[0], argv[0]);
        return 2;
    }
    HevcRepeatPart part;
    if (argc > options && std::string(argv[options]) != "-") part.longestRun = uint32_t(std::stoul(argv[options]));
    if (argc > options + 1) part.orderBits = uint32_t(std::stoul(argv[options + 1]));
    std::ifstream in(argv[2], std::ios::binary);
    const std::vector<uint8_t> data(std::istreambuf_iterator<char>(in), {});
    if (data.empty()) {
        std::fprintf(stderr, "cannot read %s\n", argv[2]);
        return 1;
    }
    const std::vector<Bytes> units = split(data);
    if (mode == "time") return time(units, part);

    std::vector<uint32_t> counts;
    for (const char* c = argv[3]; *c;) {
        char* end = nullptr;
        counts.push_back(uint32_t(std::strtoul(c, &end, 10)));
        c = *end == ',' ? end + 1 : end;
        if (end == c && *end) return 2;
    }
    if (counts.size() != units.size()) {
        std::fprintf(stderr, "%zu frames but %zu counts\n", units.size(), counts.size());
        return 1;
    }
    std::ofstream out(argv[4], std::ios::binary);
    HevcRepeats w([&](const HevcAccessUnit& u) {
        for (const Bytes& p : u.pieces) out.write(reinterpret_cast<const char*>(p.data()), std::streamsize(p.size()));
        return bool(out);
    });
    if (!w.beginPart(part)) return fail(w);
    for (size_t i = 0; i < units.size(); ++i)
        if (!w.frame(units[i], counts[i])) return fail(w);
    if (!w.endPart()) return fail(w);
    out.close();
    if (!out) {
        std::fprintf(stderr, "cannot write %s\n", argv[4]);
        return 1;
    }
    std::printf("%llu encoded, %llu repeats\n", static_cast<unsigned long long>(w.stats().coded),
                static_cast<unsigned long long>(w.stats().repeats));
    return 0;
}
