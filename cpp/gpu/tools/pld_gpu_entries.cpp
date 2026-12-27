// What a driver reads for each pipeline of a kernel (src/one_entry.h): its entry with all that this reads, and no more.
//   pld-gpu-entries <module.spv>...     a line each: the module, the entry, the module's bytes, the entry's own
//   pld-gpu-entries --to <folder> ...   and writes each to <folder>/<module>.<entry>.spv, for spirv-val or a look
#include "../src/one_entry.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

int main(int argc, char** argv) {
    std::filesystem::path to;
    int first = 1;
    if (argc > 2 && std::string_view(argv[1]) == "--to") to = argv[2], first = 3;
    if (first >= argc) return std::fprintf(stderr, "usage: pld-gpu-entries [--to <folder>] <module.spv>...\n"), 2;
    int bad = 0;
    for (int a = first; a < argc; ++a) {
        const std::filesystem::path path = argv[a];
        std::ifstream f(path, std::ios::binary);
        const std::vector<uint8_t> all((std::istreambuf_iterator<char>(f)), {});
        std::vector<uint32_t> w(all.size() / 4);
        std::memcpy(w.data(), all.data(), 4 * w.size());
        size_t entries = 0;
        for (size_t i = 5; i < w.size() && w[i] >> 16; i += w[i] >> 16) {
            if ((w[i] & 0xffff) != 15 || w[i] >> 16 < 4 || i + (w[i] >> 16) > w.size()) continue;  // OpEntryPoint
            const char* at = reinterpret_cast<const char*>(&w[i + 3]);
            const std::string name(at, strnlen(at, 4 * ((w[i] >> 16) - 3)));
            const std::vector<uint8_t> own = palladion::gpu::withEntries(all, std::array{std::string_view(name)});
            std::printf("%s %s %zu %zu\n", path.stem().c_str(), name.c_str(), all.size(), own.size());
            ++entries, bad += own.empty();
            if (to.empty() || own.empty()) continue;
            const std::filesystem::path file = to / (path.stem().string() + "." + name + ".spv");
            std::ofstream out(file, std::ios::binary);
            out.write(reinterpret_cast<const char*>(own.data()), std::streamsize(own.size()));
            out.close();
            if (!out) std::fprintf(stderr, "%s: not written\n", file.c_str()), ++bad;
        }
        if (!entries) std::fprintf(stderr, "%s: no entry in it\n", path.c_str()), ++bad;
    }
    return bad ? 1 : 0;
}
