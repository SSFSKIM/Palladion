// Bits of a NAL unit: a reader that skips emulation prevention bytes and never reads past the end, and a writer that
// inserts them (H.265 7.3.1.1, 7.4.2, 9.2).
#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace palladion::media::hevc {

// Copyable, so a copy marks a place to read from again. Past the end it returns zeros and ok() turns false.
class BitReader {
public:
    BitReader() = default;
    explicit BitReader(std::span<const uint8_t> nal) : data_(nal.data()), size_(nal.size()) {}

    uint32_t u(uint32_t n) {  // n <= 32
        uint64_t v = 0;
        while (n) {
            if (!left_ && !next()) return 0;
            const uint32_t take = n < left_ ? n : left_;
            left_ -= take;
            v = v << take | ((cur_ >> left_) & ((1u << take) - 1));
            read_ += take;
            n -= take;
        }
        return uint32_t(v);
    }
    bool flag() { return u(1) != 0; }
    uint32_t ue() {
        uint32_t zeros = 0;
        while (!flag()) {
            if (!ok_ || ++zeros > 31) return ok_ = false, 0;
        }
        return (1u << zeros) - 1 + u(zeros);
    }
    int32_t se() {
        const uint32_t k = ue();
        return k & 1 ? int32_t(k / 2 + 1) : -int32_t(k / 2);
    }

    bool ok() const { return ok_; }
    uint64_t bits() const { return read_; }      // payload bits read so far
    bool aligned() const { return left_ == 0; }
    size_t offset() const { return at_; }        // when aligned: the NAL unit's next byte

private:
    bool next() {
        if (at_ >= size_) return ok_ = false;
        uint8_t b = data_[at_++];
        if (zeros_ >= 2 && b == 3) {
            zeros_ = 0;
            if (at_ >= size_) return ok_ = false;
            b = data_[at_++];
        }
        zeros_ = b ? 0 : zeros_ + 1;
        cur_ = b;
        left_ = 8;
        return true;
    }

    const uint8_t* data_ = nullptr;
    size_t size_ = 0, at_ = 0;
    uint64_t read_ = 0;
    uint32_t zeros_ = 0, left_ = 0;
    uint8_t cur_ = 0;
    bool ok_ = true;
};

// Appends to `out`, which it does not own. Starts a NAL unit, or continues one behind a byte that is not zero.
class BitWriter {
public:
    explicit BitWriter(std::vector<uint8_t>& out) : out_(&out) {}

    void u(uint32_t n, uint32_t v) {  // n <= 32, v < 2^n
        acc_ = acc_ << n | v;
        held_ += n;
        while (held_ >= 8) {
            held_ -= 8;
            byte(uint8_t(acc_ >> held_));
        }
    }
    void flag(bool v) { u(1, v); }
    void ue(uint32_t v) {  // v < 2^32 - 1
        const uint32_t n = uint32_t(std::bit_width(v + 1));
        u(n - 1, 0);
        u(n, v + 1);
    }
    void se(int32_t v) { ue(v > 0 ? 2 * uint32_t(v) - 1 : 2 * (0u - uint32_t(v))); }
    // The next `bits` payload bits of `from`.
    void copy(BitReader from, uint64_t bits) {
        for (; bits >= 32; bits -= 32) u(32, from.u(32));
        const uint32_t rest = uint32_t(bits);
        u(rest, from.u(rest));
    }
    void align() {
        if (held_) u(8 - held_, 0);
    }
    void trailing() {  // rbsp_trailing_bits() and byte_alignment(): a one, then zeros to the byte's end
        u(1, 1);
        align();
    }

private:
    void byte(uint8_t b) {
        if (zeros_ >= 2 && b <= 3) {
            out_->push_back(3);
            zeros_ = 0;
        }
        out_->push_back(b);
        zeros_ = b ? 0 : zeros_ + 1;
    }

    std::vector<uint8_t>* out_;
    uint64_t acc_ = 0;
    uint32_t held_ = 0, zeros_ = 0;
};

}  // namespace palladion::media::hevc
