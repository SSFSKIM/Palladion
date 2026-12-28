#include "palladion/media/clip.h"

#include "spare.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <sstream>

namespace palladion::media {

namespace {

// Further than this, a decoder started at the frame is there sooner than one reading on.
constexpr int64_t kReadOn = 48;

// One plane's rows: of luma and alpha, and of either colour.
size_t rowBytes(const ClipFile& c) { return size_t(c.width) * (c.bits > 8 ? 2 : 1); }
size_t colourRowBytes(const ClipFile& c) { return (c.halfAcross ? size_t(c.width + 1) / 2 : c.width) * (c.bits > 8 ? 2 : 1); }
size_t colourRows(const ClipFile& c) { return c.halfDown ? (size_t(c.height) + 1) / 2 : c.height; }
std::string layout(const ClipFile& c) {
    const std::string kind = c.rgb ? (c.alpha ? "gbrap" : "gbrp") : std::string(c.alpha ? "yuva" : "yuv") + (c.halfDown ? "420p" : c.halfAcross ? "422p" : "444p");
    return kind + (c.bits > 8 ? "10le" : "");
}

}  // namespace

uint64_t ClipFile::frameBytes() const { return rowBytes(*this) * height * (alpha ? 2 : 1) + 2 * colourRowBytes(*this) * colourRows(*this); }

std::optional<ClipFile> openClip(const std::string& file, std::string* error, const std::string& ffprobe) {
    const auto refuse = [&](const std::string& why) {
        if (error) *error = "clip " + file + ": " + why;
        return std::nullopt;
    };
    const RunResult r = run(ffprobe, {"-v", "error", "-select_streams", "v:0", "-show_entries",
                                      "stream=codec_name,width,height,pix_fmt,avg_frame_rate:"
                                      "stream_side_data=rotation:packet=pts_time,flags", "-of",
                                      "compact=nk=0", "file:" + file});
    if (r.status != 0) return refuse("cannot be read: " + r.err);
    ClipFile c;
    c.file = file;
    std::string format;
    std::vector<double> times;
    std::istringstream lines(r.out);
    for (std::string line; std::getline(lines, line);) {
        std::map<std::string, std::string> f;
        std::istringstream fields(line);
        for (std::string field; std::getline(fields, field, '|');)
            if (const size_t eq = field.find('='); eq != std::string::npos) f[field.substr(0, eq)] = field.substr(eq + 1);
        if (line.starts_with("packet|")) {
            // One the file says to decode and not to show has a D.
            if (f["flags"].find('D') != std::string::npos) continue;
            char* end = nullptr;
            const double t = std::strtod(f["pts_time"].c_str(), &end);
            if (end == f["pts_time"].c_str()) return refuse("a frame has no time");
            times.push_back(t);
        } else if (line.starts_with("stream|")) {
            c.width = uint32_t(std::strtoul(f["width"].c_str(), nullptr, 10));
            c.height = uint32_t(std::strtoul(f["height"].c_str(), nullptr, 10));
            format = f["pix_fmt"], c.codec = f["codec_name"];
            for (const auto& [name, value] : f)
                if (name.ends_with("rotation")) {  // counterclockwise
                    const double quarters = -std::strtod(value.c_str(), nullptr) / 90;
                    if (quarters != std::round(quarters)) return refuse("it is to be shown turned by " + value + " degrees; whole quarters are read");
                    c.turned = uint8_t(int(std::fmod(quarters, 4) + 4) % 4);
                }
            if (std::sscanf(f["avg_frame_rate"].c_str(), "%u/%u", &c.rate.num, &c.rate.den) != 2) c.rate = {0, 0};
        }
    }
    if (!c.width || !c.height || times.empty()) return refuse("holds no video");
    const auto has = [&](const char* part) { return format.find(part) != std::string::npos; };
    // A picture of one grey is read as one of three equal colours.
    const bool grey = format.starts_with("gray") || format.starts_with("ya8") || format.starts_with("ya16") || format.starts_with("mono");
    c.rgb = has("rgb") || has("bgr") || has("gbr") || format == "pal8" || grey;
    if (!(c.rgb || format.starts_with("yuv") || format.starts_with("nv12") || format.starts_with("p010")))
        return refuse("its pixel format " + format + " is not read");
    c.alpha = format.starts_with("yuva") || has("rgba") || has("bgra") || has("argb") || has("abgr") || has("gbrap") || format.starts_with("ya8") || format.starts_with("ya16") || format == "pal8";
    c.bits = (format.ends_with("le") || format.ends_with("be")) && !has("565") && !has("555") && !has("444le") && !has("444be") ? 10 : 8;
    // Colour that is as fine as the picture stays so: red letters on black are soft otherwise.
    c.halfAcross = !c.rgb && !has("444");
    c.halfDown = c.halfAcross && !has("422");
    if (!c.rate.num || !c.rate.den) return refuse("it states no frame rate");
    c.frames = int64_t(times.size());
    std::sort(times.begin(), times.end());
    for (size_t i = 0; i < times.size(); ++i)
        c.even = c.even && std::fabs(times[i] - times[0] - double(i) * c.rate.den / c.rate.num) * c.rate.num <= 0.45 * c.rate.den;
    c.times = std::move(times);
    return c;
}

namespace {
std::atomic<bool> g_noDevice{false};  // the device's decoder gave not even the first frame of a file that the processor's reads: it isn't tried again
}
ClipCursor::Decoder ClipCursor::decoderOf(const ClipFile& c) {
    // Their standards say every sample. A decoder of ProRes may give others.
    static constexpr const char* kExact[] = {"h264", "hevc", "vp9", "av1"};
    const bool exact = std::find(std::begin(kExact), std::end(kExact), c.codec) != std::end(kExact);
    return exact && c.halfDown && !c.alpha && uint64_t(c.width) * c.height > 1920 * 1088 ? Decoder::Device : Decoder::Processor;
}
ClipCursor::ClipCursor(ClipFile clip, std::string ffmpeg) : ClipCursor(clip, std::move(ffmpeg), g_noDevice ? Decoder::Processor : decoderOf(clip)) {}
ClipCursor::ClipCursor(ClipFile clip, std::string ffmpeg, Decoder decoder)
    : clip_(std::move(clip)), ffmpeg_(std::move(ffmpeg)), decoder_(decoder), spare_(std::make_shared<Spare>(2)) {}

bool ClipCursor::seek(int64_t n, std::string* error) {
    child_.reset();
    std::vector<std::string> args = {"-hide_banner", "-nostats", "-loglevel", "error", "-noautorotate"};
    // Its frames come back to the processor by themselves. Its first error ends it (-xerror): a frame that it left out would
    // give the next one that frame's place, and the processor's decoder may have it.
#if defined(__APPLE__)
    if (decoder_ == Decoder::Device) args.insert(args.end(), {"-xerror", "-hwaccel", "videotoolbox"});
#else
    if (decoder_ == Decoder::Device) args.insert(args.end(), {"-xerror", "-hwaccel", "cuda"});
#endif
    if (n > 0) {
        // Its own time, less what ffprobe's six decimals may have added: the decoder starts at the key frame before and
        // drops what is earlier. ffmpeg rounds this to the stream's clock, which may tick only once a frame, so a time
        // between two frames would name either.
        char at[40];
        std::snprintf(at, sizeof at, "%.6f", clip_.times[size_t(n)] - 0.000002);
        args.insert(args.end(), {"-seek_timestamp", "1", "-ss", at});
    }
    // The planes as they are: no change of rate, range or matrix, and of a deeper file ten bits.
    args.insert(args.end(), {"-i", "file:" + clip_.file, "-map", "0:v:0", "-fps_mode", "passthrough", "-pix_fmt",
                             layout(clip_), "-f", "rawvideo", "pipe:1"});
    child_ = ChildReader::start(ffmpeg_, args, error);
    next_ = n;
    return child_ != nullptr;
}

bool ClipCursor::failed(int64_t n, std::string* error) {
    if (error) *error = "clip " + clip_.file + ": frame " + std::to_string(n) + " cannot be read: " + child_->diagnostics();
    child_.reset();
    return false;
}

bool ClipCursor::read(int64_t n, ClipFrame* out, std::string* error) {
    if (n < 0 || n >= clip_.frames) {
        if (error)
            *error = "clip " + clip_.file + ": there is no frame " + std::to_string(n) + " (it has " +
                     std::to_string(clip_.frames) + ")";
        return false;
    }
    if (decoder_ == Decoder::Processor) return readOn(n, out, error);
    if (readOn(n, out, error)) return gave_ = true;
    // No such device, no room on it, or a file that no decoder gets through.
    decoder_ = Decoder::Processor;
    child_.reset();
    if (!readOn(n, out, error)) return false;
    if (error) error->clear();
    if (!gave_) g_noDevice = true;
    return true;
}

bool ClipCursor::readOn(int64_t n, ClipFrame* out, std::string* error) {
    if ((!child_ || n < next_ || n - next_ > kReadOn) && !seek(n, error)) return false;
    const uint64_t size = clip_.frameBytes();
    for (; next_ < n; ++next_) {
        scratch_.resize(size);
        if (!child_->read(scratch_)) return failed(n, error);
    }
    const std::shared_ptr<Spare::Bytes> held = spare_->take(size);
    const std::shared_ptr<const uint8_t[]> bytes(held, held->data());
    if (!child_->read({held->data(), size})) return failed(n, error);
    ++next_;
    const size_t row = rowBytes(clip_), colour = colourRowBytes(clip_), rows = colourRows(clip_);
    const uint8_t *luma = bytes.get(), *cb = luma + row * clip_.height, *cr = cb + colour * rows, *alpha = cr + colour * rows;
    out->planes = {clip_.width, clip_.height, clip_.bits, {luma, row}, {cb, colour}, {cr, colour}, clip_.halfAcross, clip_.halfDown, {}, clip_.bits, true, false};
    if (clip_.alpha) out->planes.alpha = {alpha, row};
    out->size = size;
    out->bytes = bytes;
    return true;
}

}  // namespace palladion::media
