#include "palladion/media/clip.h"

#include <algorithm>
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

size_t rowBytes(const ClipFile& c) { return size_t(c.width) * (c.bits > 8 ? 2 : 1); }
size_t chromaRowBytes(const ClipFile& c) { return (c.halfAcross ? size_t(c.width + 1) / 2 : c.width) * 2 * (c.bits > 8 ? 2 : 1); }
size_t chromaRows(const ClipFile& c) { return c.halfDown ? (size_t(c.height) + 1) / 2 : c.height; }
const char* layout(const ClipFile& c) {
    if (c.halfDown) return c.bits > 8 ? "p010le" : "nv12";
    if (c.halfAcross) return c.bits > 8 ? "p210le" : "nv16";
    return c.bits > 8 ? "p410le" : "nv24";
}

}  // namespace

uint64_t ClipFile::frameBytes() const { return rowBytes(*this) * height + chromaRowBytes(*this) * chromaRows(*this); }

std::optional<ClipFile> openClip(const std::string& file, std::string* error, const std::string& ffprobe) {
    const auto refuse = [&](const std::string& why) {
        if (error) *error = "clip " + file + ": " + why;
        return std::nullopt;
    };
    const RunResult r = run(ffprobe, {"-v", "error", "-select_streams", "v:0", "-show_entries",
                                      "stream=width,height,pix_fmt,avg_frame_rate:"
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
            format = f["pix_fmt"];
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
    if (!(format.starts_with("yuv") || format.starts_with("nv12") || format.starts_with("p010")) || format.starts_with("yuva"))
        return refuse("its pixel format " + format + " is not read");
    c.bits = format.ends_with("le") || format.ends_with("be") ? 10 : 8;
    // Colour that is as fine as the picture stays so: red letters on black are soft otherwise.
    c.halfAcross = format.find("444") == std::string::npos;
    c.halfDown = c.halfAcross && format.find("422") == std::string::npos;
    if (!c.rate.num || !c.rate.den) return refuse("it states no frame rate");
    c.frames = int64_t(times.size());
    std::sort(times.begin(), times.end());
    for (size_t i = 0; i < times.size(); ++i)
        c.even = c.even && std::fabs(times[i] - times[0] - double(i) * c.rate.den / c.rate.num) * c.rate.num <= 0.45 * c.rate.den;
    c.times = std::move(times);
    return c;
}

ClipCursor::ClipCursor(ClipFile clip, std::string ffmpeg) : clip_(std::move(clip)), ffmpeg_(std::move(ffmpeg)) {}

bool ClipCursor::seek(int64_t n, std::string* error) {
    child_.reset();
    std::vector<std::string> args = {"-hide_banner", "-nostats", "-loglevel", "error", "-noautorotate"};
    if (n > 0) {
        // Its own time, less what ffprobe's six decimals may have added: the decoder starts at the key frame before and
        // drops what is earlier. ffmpeg rounds this to the stream's clock, which may tick only once a frame, so a time
        // between two frames would name either.
        char at[40];
        std::snprintf(at, sizeof at, "%.6f", clip_.times[size_t(n)] - 0.000002);
        args.insert(args.end(), {"-seek_timestamp", "1", "-ss", at});
    }
    // The planes as they are: no change of rate, range or matrix, only their layout.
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

bool ClipCursor::readInto(int64_t n, uint8_t* luma, size_t lumaPitch, uint8_t* chroma, size_t chromaPitch,
                          std::string* error) {
    if (n < 0 || n >= clip_.frames) {
        if (error)
            *error = "clip " + clip_.file + ": there is no frame " + std::to_string(n) + " (it has " +
                     std::to_string(clip_.frames) + ")";
        return false;
    }
    if ((!child_ || n < next_ || n - next_ > kReadOn) && !seek(n, error)) return false;
    for (; next_ < n; ++next_) {
        scratch_.resize(clip_.frameBytes());
        if (!child_->read(scratch_)) return failed(n, error);
    }
    const auto plane = [&](uint8_t* to, size_t pitch, size_t row, size_t rows) {
        if (pitch == row) return child_->read({to, row * rows});
        scratch_.resize(std::max(scratch_.size(), row * rows));
        if (!child_->read({scratch_.data(), row * rows})) return false;
        for (size_t y = 0; y < rows; ++y) std::memcpy(to + y * pitch, scratch_.data() + y * row, row);
        return true;
    };
    if (!plane(luma, lumaPitch, rowBytes(clip_), clip_.height) ||
        !plane(chroma, chromaPitch, chromaRowBytes(clip_), chromaRows(clip_)))
        return failed(n, error);
    ++next_;
    return true;
}

bool ClipCursor::read(int64_t n, ClipFrame* out, std::string* error) {
    const size_t row = rowBytes(clip_), lumaBytes = row * clip_.height;
    std::shared_ptr<uint8_t[]> bytes(new uint8_t[clip_.frameBytes()]);
    if (!readInto(n, bytes.get(), row, bytes.get() + lumaBytes, chromaRowBytes(clip_), error)) return false;
    out->planes = {clip_.width, clip_.height, clip_.bits, bytes.get(), row, bytes.get() + lumaBytes, chromaRowBytes(clip_), clip_.halfAcross, clip_.halfDown};
    out->size = clip_.frameBytes();
    out->bytes = std::move(bytes);
    return true;
}

}  // namespace palladion::media
