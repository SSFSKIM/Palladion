#include "x264_stream.h"

#include <array>
#include <cstdarg>
#include <cstdio>
#include <optional>

extern "C" {
#include <x264.h>
}

namespace palladion::media {

namespace {

// log2_max_frame_num, which x264 states for a decoder that keeps one picture.
constexpr uint32_t kNumberBits = 4;
constexpr uint8_t kStart[4] = {0, 0, 0, 1};

// A NAL unit's bytes from its payload's: a 3 where a start code would arise.
class Escaped {
public:
    explicit Escaped(std::vector<uint8_t>& out) : out_(out) {}
    void put(uint8_t b) {
        if (zeros_ >= 2 && b <= 3) out_.push_back(3), zeros_ = 0;
        out_.push_back(b);
        zeros_ = b ? 0 : zeros_ + 1;
    }

private:
    std::vector<uint8_t>& out_;
    int zeros_ = 0;
};

class Bits {
public:
    void u(uint32_t value, uint32_t bits) {
        while (bits-- > 0) put(value >> bits & 1);
    }
    void ue(uint32_t value) {
        const uint32_t v = value + 1, bits = 32 - uint32_t(__builtin_clz(v));
        u(0, bits - 1), u(v, bits);
    }
    // The trailing 1, and zeros to the byte's end.
    const std::vector<uint8_t>& close() {
        put(1);
        while (at_) put(0);
        return bytes_;
    }

private:
    void put(uint32_t bit) {
        if (!at_) bytes_.push_back(0);
        bytes_.back() |= uint8_t(bit << (7 - at_));
        at_ = (at_ + 1) % 8;
    }
    std::vector<uint8_t> bytes_;
    uint32_t at_ = 0;
};

// An unsigned Exp-Golomb code at `at`, which goes past it.
std::optional<uint32_t> readUe(std::span<const uint8_t> b, size_t& at) {
    const auto bit = [&](size_t i) { return uint32_t(b[i / 8] >> (7 - i % 8) & 1); };
    uint32_t zeros = 0;
    for (; at < b.size() * 8 && !bit(at); ++at) ++zeros;
    if (zeros > 20 || at + zeros >= b.size() * 8) return std::nullopt;
    uint32_t v = 0;
    for (uint32_t i = 0; i <= zeros; ++i) v = v << 1 | bit(at++);
    return v - 1;
}

}  // namespace

bool appendNumbered(std::vector<uint8_t>& out, std::span<const uint8_t> unit, uint32_t number) {
    size_t at = 0;
    while (at < unit.size() && !unit[at]) ++at;  // the start code: zeros and a 1
    if (at < 2 || at + 2 >= unit.size() || unit[at] != 1) return false;
    const size_t head = at + 1;
    // The payload's first bytes, more than the fields up to the number take with any picture: two at least are left behind it, by
    // which alone the escapes of the rest go, and that is copied as it is.
    std::array<uint8_t, 12> first{};
    size_t n = 0;
    int zeros = 0;
    for (at = head + 1; at < unit.size() && n < first.size(); ++at) {
        const uint8_t b = unit[at];
        if (zeros >= 2 && b == 3) {
            zeros = 0;
            continue;
        }
        zeros = b ? 0 : zeros + 1;
        first[n++] = b;
    }
    const std::span<uint8_t> fields(first.data(), n);
    size_t bit = 0;
    for (int i = 0; i < 3; ++i)  // the first macroblock, the slice's type, the picture parameter set
        if (!readUe(fields, bit)) return false;
    if (bit + kNumberBits > 80 || bit + kNumberBits > n * 8) return false;
    for (uint32_t i = 0; i < kNumberBits; ++i, ++bit) {
        uint8_t& b = fields[bit / 8];
        const uint8_t mask = uint8_t(0x80 >> bit % 8);
        b = number >> (kNumberBits - 1 - i) & 1 ? b | mask : b & ~mask;
    }
    out.insert(out.end(), unit.begin(), unit.begin() + long(head) + 1);
    Escaped to(out);
    for (const uint8_t b : fields) to.put(b);
    out.insert(out.end(), unit.begin() + long(at), unit.end());
    return true;
}

// 7.3.3 and 7.3.4 as x264's own parameter sets have them: frames only, order by number (type 2), one reference, no weights,
// run-length coded, and the deblocking filter said in the slice.
void appendRepeat(std::vector<uint8_t>& out, uint32_t macroblocks, uint32_t number) {
    Bits b;
    b.ue(0), b.ue(5), b.ue(0), b.u(number, kNumberBits);  // the first macroblock, P in every slice, the parameter set
    b.u(0, 1), b.u(0, 1), b.u(0, 1);                      // the references as they are: how many, in what order, what goes
    b.ue(0), b.ue(1);                                     // no change of the quantizer; no filter
    b.ue(macroblocks);
    out.insert(out.end(), std::begin(kStart), std::end(kStart));
    out.push_back(0x41);  // a slice of a reference picture
    Escaped to(out);
    for (const uint8_t v : b.close()) to.put(v);
}

X264Stream::~X264Stream() {
    if (x264_) x264_encoder_close(x264_);
}

std::string X264Stream::open() {
    if (std::string why = validate(format_); !why.empty()) return why;
    x264_param_t p;
    if (x264_param_default_preset(&p, "ultrafast", nullptr) < 0) return "x264 has no preset ultrafast";
    p.pf_log = [](void* to, int level, const char* form, va_list args) {
        char line[256];
        std::vsnprintf(line, sizeof line, form, args);
        if (level <= X264_LOG_ERROR) static_cast<std::string*>(to)->assign(line);
    };
    p.p_log_private = &said_;
    p.i_log_level = X264_LOG_ERROR;
    p.i_width = int(format_.width), p.i_height = int(format_.height), p.i_csp = X264_CSP_NV12, p.i_bitdepth = 8;
    p.i_fps_num = format_.rate.num, p.i_fps_den = format_.rate.den, p.b_vfr_input = 0;
    // Key frames are asked for: it counts the pictures it is given, and not the repeats.
    p.i_keyint_max = X264_KEYINT_MAX_INFINITE, p.b_open_gop = 0;
    p.rc.i_rc_method = X264_RC_CQP, p.rc.i_qp_constant = int(qp_);
    p.b_annexb = 1, p.b_repeat_headers = 1, p.b_aud = 0;
    p.b_stitchable = 1;  // chunks of several streams are joined under one header
    const ColourTags tags = videoTags(format_);
    p.vui.i_colorprim = tags.primaries, p.vui.i_transfer = tags.transfer, p.vui.i_colmatrix = tags.matrix;
    p.vui.b_fullrange = tags.fullRange, p.vui.i_chroma_loc = tags.chromaLocation;
    x264_ = x264_encoder_open(&p);
    return x264_ ? std::string() : "x264 did not open: " + said_;
}

std::string X264Stream::encode(const Picture& from, bool key, uint32_t count) {
    x264_picture_t in, out;
    x264_picture_init(&in);
    in.i_type = key ? X264_TYPE_IDR : X264_TYPE_P;
    in.i_pts = given_++;
    in.img.i_csp = X264_CSP_NV12, in.img.i_plane = 2;
    in.img.plane[0] = const_cast<uint8_t*>(from.luma), in.img.i_stride[0] = int(from.lumaPitch);
    in.img.plane[1] = const_cast<uint8_t*>(from.chroma), in.img.i_stride[1] = int(from.chromaPitch);
    waiting_.push_back({count, true});
    x264_nal_t* units = nullptr;
    int n = 0;
    const int bytes = x264_encoder_encode(x264_, &units, &n, &in, &out);
    return take(bytes, units, n);
}

// What a call of x264's gave: the oldest picture it had, or none yet.
std::string X264Stream::take(int bytes, const void* given, int count) {
    if (bytes < 0) return "x264 failed: " + said_;
    if (!bytes) return {};
    if (waiting_.empty()) return "x264 gave out a picture it was not given";
    const auto* units = static_cast<const x264_nal_t*>(given);
    bytes_.clear();
    bool key = false, sliced = false;
    for (int i = 0; i < count; ++i) {
        const std::span<const uint8_t> unit(units[i].p_payload, size_t(units[i].i_payload));
        switch (units[i].i_type) {
            case NAL_SEI: continue;  // x264's own words about itself
            case NAL_SLICE_IDR: key = true, sliced = true; break;
            case NAL_SLICE:
                if (!units[i].i_ref_idc) return "x264 made a picture that is no reference";
                if (!appendNumbered(bytes_, unit, (number_ + 1) % (1u << kNumberBits))) return "a slice of x264's cannot be read";
                sliced = true;
                continue;
            default: break;
        }
        bytes_.insert(bytes_.end(), unit.begin(), unit.end());
    }
    if (!sliced) return "x264 gave out no picture";
    number_ = key ? 0 : (number_ + 1) % (1u << kNumberBits);
    if (!out_.frame(bytes_, true)) return "the stream's bytes were not taken";
    const uint32_t frames = waiting_.front().frames;
    waiting_.pop_front();
    if (std::string why = repeat(frames - 1); !why.empty()) return why;
    return settle();
}

std::string X264Stream::repeat(uint32_t frames) {
    const uint32_t macroblocks = (format_.width + 15) / 16 * ((format_.height + 15) / 16);
    for (; frames > 0; --frames) {
        bytes_.clear();
        appendRepeat(bytes_, macroblocks, number_ = (number_ + 1) % (1u << kNumberBits));
        if (!out_.frame(bytes_, false)) return "the stream's bytes were not taken";
    }
    return {};
}

std::string X264Stream::settle() {
    for (; !waiting_.empty() && !waiting_.front().picture; waiting_.pop_front()) {
        if (!waiting_.front().frames) out_.partEnds();
        else if (std::string why = repeat(waiting_.front().frames); !why.empty()) return why;
    }
    return {};
}

std::string X264Stream::more(uint32_t count) {
    waiting_.push_back({count, false});
    return settle();
}

std::string X264Stream::endPart() {
    waiting_.push_back({0, false});
    return settle();
}

std::string X264Stream::finish() {
    while (x264_encoder_delayed_frames(x264_) > 0) {
        x264_picture_t out;
        x264_nal_t* units = nullptr;
        int n = 0;
        const int bytes = x264_encoder_encode(x264_, &units, &n, nullptr, &out);
        if (std::string why = take(bytes, units, n); !why.empty()) return why;
    }
    return waiting_.empty() ? std::string() : "x264 kept " + std::to_string(waiting_.size()) + " pictures to itself";
}

std::string x264Settings(uint32_t qp) { return "x264 " X264_POINTVER " h264 ultrafast qp " + std::to_string(qp); }

}  // namespace palladion::media
