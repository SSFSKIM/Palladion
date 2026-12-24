#include "aac.h"

#include "loudness.h"
#include "palladion/media/assembly.h"

#include <faac.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <vector>

namespace palladion::media {

namespace {

// Up to 256 kbit/s, which speech does not use up: at 192 as FFmpeg's encoder was asked for, music has its noise 4 to 5 dB
// nearer to what the ear can tell. No noise substitution: at this rate it saves nothing.
// The band is as wide as FFmpeg's was; at 22 kHz cymbals have audible noise.
constexpr uint32_t kBitRate = 256000, kBandwidth = 21000;

struct Close {
    void operator()(faac_encoder* e) const { faac_encoder_close(&e); }
};

}  // namespace

bool encodeAac(std::span<const float> samples, uint32_t channels, Adts* out, std::string* error) {
    const auto refused = [&](faac_status s) {
        if (error) *error = std::string("encoding the sound failed: ") + faac_strerror(s);
        return false;
    };
    faac_params p;
    if (const faac_status s = faac_params_init(&p, sizeof p); s < 0) return refused(s);
    p.sample_rate = kMixRate;
    p.channels = 2;
    p.object_type = FAAC_OBJ_LC;
    p.flags = FAAC_FLAG_TNS;
    p.bit_rate = kBitRate;
    p.bandwidth = kBandwidth;
    p.stream_format = FAAC_STREAM_ADTS;
    p.input_format = FAAC_INPUT_FLOAT;
    faac_encoder* opened = nullptr;
    if (const faac_status s = faac_encoder_open(&p, &opened); s < 0) return refused(s);
    const std::unique_ptr<faac_encoder, Close> encoder(opened);
    faac_encoder_info info{};
    info.struct_size = sizeof info;
    if (const faac_status s = faac_encoder_get_info(encoder.get(), &info); s < 0) return refused(s);

    const size_t frames = samples.size() / channels, packet = info.frame_samples;
    std::vector<float> both(channels == 1 ? 2 * packet : 0);
    std::vector<uint8_t> bytes(info.max_output_bytes);
    out->bytes.clear();
    out->bytes.reserve(frames / kMixRate * (kBitRate / 8) + 65536);
    out->at = {0};
    // The encoder gives a packet a call once it holds enough to look ahead; asked with nothing more, it gives the rest.
    for (size_t at = 0;;) {
        const size_t n = std::min(packet, frames - at);
        const float* in = samples.data() + at * channels;
        if (channels == 1) {
            for (size_t i = 0; i < n; ++i) both[2 * i] = both[2 * i + 1] = in[i];
            in = both.data();
        }
        uint32_t written = 0;
        const faac_status s = faac_encoder_encode(encoder.get(), n ? in : nullptr, uint32_t(2 * n), bytes.data(),
                                                  uint32_t(bytes.size()), &written);
        if (s < 0) return refused(s);
        if (written) {
            out->bytes.append(reinterpret_cast<const char*>(bytes.data()), written);
            out->at.push_back(out->bytes.size());
        } else if (n == 0) {
            return true;
        }
        at += n;
    }
}

namespace {

// The transform windows of packet i, or -1 when it does not open with a pair of channels sharing one (two channels with
// windows of their own state the second's deep inside the packet).
int windows(const Adts& aac, size_t i) {
    const unsigned a = static_cast<unsigned char>(aac.bytes[aac.at[i] + 7]), b = static_cast<unsigned char>(aac.bytes[aac.at[i] + 8]);
    if (a >> 5 != 1 || !(a & 1)) return -1;  // channel_pair_element, common_window
    return int(b >> 4 & 7);                  // window_sequence and window_shape
}

// A mix is encoded as pieces side by side and their packets joined. Packet k holds the transform of samples (k-1) x 1024
// to (k+1) x 1024 and nothing of other packets, so on one grid of 1024 samples the packets of two encodes are
// interchangeable, given that the windows of the two that meet are those each encode had beside it: the aliasing of their
// shared half cancels as inside one encode. Neighbouring pieces therefore overlap, and the join is where both chose the
// same windows; two that have no such place are encoded again as one. The pieces depend on the sound alone, never on the
// machine.
constexpr int64_t kPacket = 1024, kPiece = 5 * int64_t(kMixRate) / kPacket, kOverlap = 32, kMostPieces = 32;

struct Piece {
    int64_t cut = 0;  // the track's packet where it should begin; it is encoded from kOverlap before
    Adts aac;         // empty until it is encoded
    int64_t from() const { return cut ? cut - kOverlap : 0; }
};

// Encodes the pieces that are not encoded yet, side by side.
bool encodeMissing(std::span<const float> samples, uint32_t channels, std::vector<Piece>& pieces, size_t* encodes,
                   std::string* error) {
    const int64_t n = int64_t(samples.size() / channels);
    const auto end = [&](size_t i) { return i + 1 == pieces.size() ? n : std::min(n, (pieces[i + 1].cut + kOverlap) * kPacket); };
    std::vector<size_t> todo;
    for (size_t i = 0; i < pieces.size(); ++i)
        if (pieces[i].aac.at.empty()) todo.push_back(i);
    // The longest first.
    std::ranges::stable_sort(todo, std::greater{}, [&](size_t i) { return end(i) - pieces[i].from() * kPacket; });
    std::vector<std::string> errors(todo.size());
    soundWork(todo.size(), 16, [&](size_t k) {
        Piece& p = pieces[todo[k]];
        const int64_t a = p.from() * kPacket, b = end(todo[k]);
        if (!encodeAac(samples.subspan(size_t(a) * channels, size_t(b - a) * channels), channels, &p.aac, &errors[k])) return;
        // Every packet: the joins count on where each one stands.
        const int64_t packets = (b - a + kPacket - 1) / kPacket + 1;
        if (int64_t(p.aac.frames()) != packets)
            errors[k] = "the AAC encoder gave " + std::to_string(p.aac.frames()) + " packets of a piece of the sound in place of " +
                        std::to_string(packets);
    });
    if (encodes) *encodes += todo.size();
    for (const std::string& e : errors)
        if (!e.empty()) {
            if (error) *error = e;
            return false;
        }
    return true;
}

// The track's packet nearest to b's cut from which b's packets can follow a's, or 0. A few packets in from both ends of
// the overlap: an encoder's choices settle after its start, and look ahead of its end.
int64_t joinOf(const Piece& a, const Piece& b) {
    const auto same = [&](int64_t k) {
        const int w = windows(a.aac, size_t(k - a.from()));
        return w >= 0 && w == windows(b.aac, size_t(k - b.from()));
    };
    for (int64_t d = 0; d < kOverlap - 8; ++d)
        for (const int64_t k : {b.cut + d, b.cut - d})
            if (same(k - 1) && same(k)) return k;
    return 0;
}

}  // namespace

bool encodeAacTrack(std::span<const float> samples, uint32_t channels, std::string* out, size_t* encodes, std::string* error) {
    const int64_t n = int64_t(samples.size() / channels);
    // Longer ones for a long track: past what the threads share out, each piece only costs a start and an overlap.
    const int64_t piece = std::max(kPiece, n / kPacket / kMostPieces);
    const auto silent = [&](int64_t k) {
        return std::ranges::all_of(samples.subspan(size_t(k * kPacket) * channels, size_t(kPacket) * channels), [](float x) { return x == 0; });
    };
    // None is under half as long. A cut in silence is where the next sound begins: gone over into
    // silence the encoder keeps to short windows for as long as it lasts, and begun there it has long ones.
    std::vector<Piece> pieces(1);
    for (int64_t next = piece; next + piece / 2 <= n / kPacket; next += piece) {
        int64_t cut = next;
        while (cut < n / kPacket && silent(cut)) ++cut;
        if (cut - pieces.back().cut >= piece / 2 && cut + piece / 2 <= n / kPacket) pieces.push_back({.cut = cut, .aac = {}});
    }
    std::vector<int64_t> joins;  // where each piece's packets begin, and the end of the last's
    for (bool joined = false; !joined;) {
        if (!encodeMissing(samples, channels, pieces, encodes, error)) return false;
        joined = true;
        joins = {0};
        for (size_t i = 1; i < pieces.size(); ++i) joins.push_back(joinOf(pieces[i - 1], pieces[i]));
        for (size_t i = pieces.size(); --i > 0;) {
            if (joins[i]) continue;
            pieces[i - 1].aac = {};  // from its own beginning to the end of the one after it
            pieces.erase(pieces.begin() + std::ptrdiff_t(i));
            joined = false;
        }
    }
    joins.push_back(pieces.back().from() + int64_t(pieces.back().aac.frames()));
    out->clear();
    for (size_t i = 0; i < pieces.size(); ++i)
        for (int64_t k = joins[i]; k < joins[i + 1]; ++k) *out += pieces[i].aac.frame(size_t(k - pieces[i].from()));
    return true;
}

}  // namespace palladion::media
