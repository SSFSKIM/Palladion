// BLAKE3's many-input routine and its one-block one, internal to the pinned library (c/blake3_impl.h
// of BLAKE3 1.8.9, `blake3_hash_many`, `blake3_compress_in_place` and `enum blake3_flags`; exported by
// libblake3.a, declared in no public header). N1 owns these prototypes (the composite's 4.4):
// leaf4_test.cpp holds the first equal to the public keyed hash for 1 to 17 inputs at every block
// count of one chunk, and path_hasher_test.cpp both to the public hash at every length of one chunk,
// so a moved pin that changes one fails there before any hash is wrong.
#pragma once
#include <cstddef>
#include <cstdint>

extern "C" {
/// Hashes `num_inputs` inputs of `blocks` 64-byte blocks each (one chunk at most), each as one
/// whole chunk under `key` with `flags`, `flags_start` on the first block and `flags_end` on the
/// last; 32 bytes of output per input into `out`. With counter 0 and no increment, and
/// CHUNK_START / CHUNK_END | ROOT, each output is the keyed hash of that input alone.
void blake3_hash_many(const std::uint8_t* const* inputs, std::size_t num_inputs, std::size_t blocks,
                      const std::uint32_t key[8], std::uint64_t counter, bool increment_counter, std::uint8_t flags,
                      std::uint8_t flags_start, std::uint8_t flags_end, std::uint8_t* out);
/// One 64-byte block of a chunk, of which `block_len` bytes count and the rest are zero, into the chaining value `cv`.
void blake3_compress_in_place(std::uint32_t cv[8], const std::uint8_t block[64], std::uint8_t block_len,
                              std::uint64_t counter, std::uint8_t flags);
/// How many inputs the many-input routine hashes side by side on this machine.
std::size_t blake3_simd_degree(void);
}

namespace palladion::scene::blake3_flags {
inline constexpr std::uint8_t kChunkStart = 1 << 0, kChunkEnd = 1 << 1, kRoot = 1 << 3, kKeyedHash = 1 << 4;
/// The key of an unkeyed hash.
inline constexpr std::uint32_t kIv[8] = {0x6A09E667, 0xBB67AE85, 0x3C6EF372, 0xA54FF53A,
                                         0x510E527F, 0x9B05688C, 0x1F83D9AB, 0x5BE0CD19};
}  // namespace palladion::scene::blake3_flags
