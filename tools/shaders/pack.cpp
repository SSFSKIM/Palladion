// pld-pack: standard input as one zstd frame, with its size and a checksum, on standard output. pld_shaderc.py's gpu mode
// packs each module's code with it; cpp/gpu/src/packed_module.cpp reads it. Decoding is as fast at every level, so this is
// the one that leaves least: a build has some fifty programs with 90 MB of kernels in each.
#include <zstd.h>

#include <cstdio>
#include <string>
#include <vector>

int main() {
    std::string in;
    char piece[1 << 16];
    while (const size_t n = std::fread(piece, 1, sizeof piece, stdin)) in.append(piece, n);
    std::vector<char> out(ZSTD_compressBound(in.size()));
    ZSTD_CCtx* c = ZSTD_createCCtx();
    ZSTD_CCtx_setParameter(c, ZSTD_c_compressionLevel, 19);
    ZSTD_CCtx_setParameter(c, ZSTD_c_checksumFlag, 1);
    const size_t n = ZSTD_compress2(c, out.data(), out.size(), in.data(), in.size());
    ZSTD_freeCCtx(c);
    if (std::ferror(stdin) || ZSTD_isError(n)) {
        std::fprintf(stderr, "pld-pack: %s\n", ZSTD_isError(n) ? ZSTD_getErrorName(n) : "cannot read standard input");
        return 1;
    }
    return std::fwrite(out.data(), 1, n, stdout) == n && std::fflush(stdout) == 0 ? 0 : 1;
}
