#include "palladion/media/small.h"

#include <zstd.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace palladion::media {
namespace {

struct Head {
    char what[16] = "palladion.small";
    uint32_t version = 1, width = 0, height = 0, frames = 0, pictures = 0;
};
constexpr uint32_t kMost = 1 << 20;  // of anything a head says, so that a damaged one asks for no memory

}  // namespace

std::span<const uint8_t> SmallFrames::operator[](int64_t frame) const {
    return std::span(pictures_).subspan(which_[size_t(frame)] * size(), size());
}

void SmallFrames::add(std::span<const uint8_t> picture, uint32_t count) {
    if (picture.empty() ? which_.empty() : picture.size() != size()) throw std::invalid_argument("not a picture of these frames");
    pictures_.insert(pictures_.end(), picture.begin(), picture.end());
    which_.insert(which_.end(), count, uint32_t(pictures_.size() / size() - 1));
}

// Each picture as what it adds to the one before, which for what stands still is nothing.
bool SmallFrames::write(const std::filesystem::path& file) const {
    Head head;
    head.width = width_, head.height = height_, head.frames = uint32_t(which_.size());
    head.pictures = uint32_t(size() ? pictures_.size() / size() : 0);
    std::vector<uint8_t> all(which_.size() * sizeof(uint32_t) + pictures_.size());
    if (!which_.empty()) std::memcpy(all.data(), which_.data(), which_.size() * sizeof(uint32_t));
    uint8_t* const out = all.data() + which_.size() * sizeof(uint32_t);
    for (size_t i = 0; i < pictures_.size(); ++i) out[i] = uint8_t(pictures_[i] - (i < size() ? 0 : pictures_[i - size()]));
    std::vector<char> packed(ZSTD_compressBound(all.size()));
    const size_t n = ZSTD_compress(packed.data(), packed.size(), all.data(), all.size(), 1);
    if (ZSTD_isError(n)) return false;
    std::ofstream f(file, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char*>(&head), sizeof head);
    f.write(packed.data(), std::streamsize(n));
    f.close();
    return bool(f);
}

std::optional<SmallFrames> SmallFrames::read(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    const std::vector<char> bytes(std::istreambuf_iterator<char>(in), {});
    Head head, right;
    if (bytes.size() < sizeof head) return std::nullopt;
    std::memcpy(&head, bytes.data(), sizeof head);
    if (std::memcmp(head.what, right.what, sizeof head.what) != 0 || head.version != right.version || !head.width || !head.height ||
        std::max({head.width, head.height, head.frames, head.pictures}) > kMost || head.pictures > head.frames)
        return std::nullopt;
    SmallFrames out(head.width, head.height);
    if (out.size() > kMost) return std::nullopt;
    const size_t index = head.frames * sizeof(uint32_t), codes = head.pictures * out.size();
    // What is said within is asked first: a damaged head could name more than there is.
    if (ZSTD_getFrameContentSize(bytes.data() + sizeof head, bytes.size() - sizeof head) != index + codes) return std::nullopt;
    std::vector<uint8_t> all(index + codes);
    if (ZSTD_decompress(all.data(), all.size(), bytes.data() + sizeof head, bytes.size() - sizeof head) != all.size()) return std::nullopt;
    out.which_.resize(head.frames);
    if (index) std::memcpy(out.which_.data(), all.data(), index);
    if (std::ranges::any_of(out.which_, [&](uint32_t w) { return w >= head.pictures; })) return std::nullopt;
    out.pictures_.assign(all.begin() + std::ptrdiff_t(index), all.end());
    for (size_t i = out.size(); i < codes; ++i) out.pictures_[i] = uint8_t(out.pictures_[i] + out.pictures_[i - out.size()]);
    return out;
}

}  // namespace palladion::media
