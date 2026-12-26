// The frames of a chunk made small, kept beside its stream (store.h): the mean of each place of a picture as its encoder read
// it (palladion/render/loop/row_hashes.h, SmallPicture). A few hundred bytes a frame, so what is asked of a whole film's
// pictures, a chunk made by an earlier run among them, is asked without decoding or drawing any.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <vector>

namespace palladion::media {

class SmallFrames {
public:
    // The file's name in an entry, beside the entry's own.
    static constexpr const char* kFile = "small";

    SmallFrames() = default;
    // `width` x `height`: places in a picture.
    SmallFrames(uint32_t width, uint32_t height) : width_(width), height_(height) {}

    uint32_t width() const { return width_; }
    uint32_t height() const { return height_; }
    int64_t frames() const { return int64_t(which_.size()); }
    size_t size() const { return size_t(3) * width_ * height_; }  // of a picture
    // Luma, Cb and Cr, one plane after another, in codes of 8 bits. It lives until the next add().
    std::span<const uint8_t> operator[](int64_t frame) const;

    // The next `count` frames, all alike; `picture` has size() codes, or none: as the frame before.
    void add(std::span<const uint8_t> picture, uint32_t count);

    bool write(const std::filesystem::path&) const;
    // Nothing for a file that is not there, or not one of these whole.
    static std::optional<SmallFrames> read(const std::filesystem::path&);

private:
    uint32_t width_ = 0, height_ = 0;
    std::vector<uint32_t> which_;  // by frame, its picture's place in `pictures_`
    std::vector<uint8_t> pictures_;
};

}  // namespace palladion::media
