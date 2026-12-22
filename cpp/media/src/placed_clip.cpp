#include "palladion/media/placed_clip.h"

#include "palladion/ir/schema.h"

namespace palladion::media {

namespace {

constexpr uint32_t kNone = 0xFFFFFFFFu;

std::string digestOf(const schema::ScenePackage& p, uint32_t blob) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string s;
    if (blob != kNone)
        for (const uint8_t x : *p.blobs()->Get(blob)->digest()->bytes()) s += kHex[x >> 4], s += kHex[x & 15];
    return s;
}

std::filesystem::path pathOf(const std::filesystem::path& blobs, const std::string& digest) {
    return blobs / "sha256" / digest.substr(0, 2) / digest;
}

// A still picture as toRgb's layout, at the clip's size.
std::optional<std::vector<float>> picture(const std::filesystem::path& file, uint32_t width, uint32_t height,
                                          std::string* error) {
    const RunResult r = run(pinnedTool("ffmpeg"),
                            {"-hide_banner", "-loglevel", "error", "-i", "file:" + file.string(), "-frames:v", "1", "-vf",
                             "scale=" + std::to_string(width) + ":" + std::to_string(height) + ":flags=lanczos", "-pix_fmt",
                             "rgb24", "-f", "rawvideo", "pipe:1"});
    if (r.status != 0 || r.out.size() != size_t(width) * height * 3) {
        if (error) *error = "the picture " + file.string() + " cannot be read: " + r.err;
        return std::nullopt;
    }
    std::vector<float> out(r.out.size());
    for (size_t i = 0; i < out.size(); ++i) out[i] = float(static_cast<unsigned char>(r.out[i])) / 255.0f;
    return out;
}

}  // namespace

std::optional<int64_t> PlacedClip::sourceAt(int64_t frame) const {
    if (frame < first || frame - first >= timing.slot) return std::nullopt;
    return sourceFrame(timing, frame - first);
}

ir::Hash PlacedClip::picture(int64_t source) const {
    const auto n = [](auto v) { return std::to_string(v); };
    const std::string s = "palladion.clip-picture.v1 " + blob + " " + n(source) + " " + n(colour.primaries) + " " +
                          n(colour.transfer) + " " + n(colour.matrix) + (colour.fullRange ? " full " : " limited ") +
                          n(colour.chromaLocation) + " bilinear " + (opening.empty() ? "-" : opening) + " " +
                          (ending.empty() ? "-" : ending);
    return ir::blake3({reinterpret_cast<const uint8_t*>(s.data()), s.size()});
}

std::vector<PlacedClip> placedClips(const schema::ScenePackage& p) {
    std::vector<PlacedClip> out;
    const auto* clips = p.composition() ? p.composition()->generated() : nullptr;
    const auto* solved = p.baked() ? p.baked()->solved() : nullptr;
    if (!clips || !solved || !p.frame_rate()) return out;
    for (const schema::GeneratedClip* c : *clips) {
        const schema::ClipFile* f = c->interpolated() ? c->interpolated() : c->file();
        if (!f || c->interval() >= solved->size()) continue;
        const schema::SolvedInterval& at = *solved->Get(c->interval());
        if (at.end() <= at.start()) continue;
        PlacedClip x;
        x.key = c->key() ? c->key()->str() : "";
        x.first = at.start();
        x.timing = {f->frames(), {uint32_t(f->rate()->num()), uint32_t(f->rate()->den())}, at.end() - at.start(),
                    {uint32_t(p.frame_rate()->num()), uint32_t(p.frame_rate()->den())},
                    c->first() != kNone && c->last() != kNone};
        x.colour = {f->primaries(), f->transfer(), f->matrix(), f->full_range(), f->chroma_location()};
        x.width = f->width(), x.height = f->height();
        x.blob = digestOf(p, f->blob()), x.opening = digestOf(p, c->first()), x.ending = digestOf(p, c->last());
        out.push_back(std::move(x));
    }
    return out;
}

std::optional<ClipFile> openClip(const PlacedClip& c, const std::filesystem::path& blobs, std::string* error) {
    const auto refuse = [&](const std::string& why) {
        if (error) *error = "clip \"" + c.key + "\": " + why;
        return std::nullopt;
    };
    if (const std::string why = validate(c.colour); !why.empty()) return refuse(why);
    std::string why;
    const std::optional<ClipFile> f = openClip(pathOf(blobs, c.blob).string(), &why);
    if (!f) return refuse(why);
    if (f->width != c.width || f->height != c.height || f->frames != c.timing.frames ||
        uint64_t(f->rate.num) * c.timing.rate.den != uint64_t(c.timing.rate.num) * f->rate.den)
        return refuse("the file " + f->file + " holds " + std::to_string(f->frames) + " frames of " + std::to_string(f->width) +
                      "x" + std::to_string(f->height) + " at " + f->rate.str() + ", and the package says " +
                      std::to_string(c.timing.frames) + " of " + std::to_string(c.width) + "x" + std::to_string(c.height) +
                      " at " + c.timing.rate.str());
    return f;
}

std::optional<ColourMatch> colourMatch(const PlacedClip& c, const ClipFile& file, const std::filesystem::path& blobs,
                                       std::string* error) {
    std::vector<float> got, wanted;
    ClipCursor cursor(file);
    for (const bool end : {false, true}) {
        const std::string& digest = end ? c.ending : c.opening;
        if (digest.empty()) continue;
        const std::optional<std::vector<float>> want = picture(pathOf(blobs, digest), c.width, c.height, error);
        ClipFrame frame;
        if (!want || !cursor.read(end ? c.timing.frames - 1 : 0, &frame, error)) return std::nullopt;
        const std::vector<float> have = toRgb(frame.planes, c.colour);
        got.insert(got.end(), have.begin(), have.end());
        wanted.insert(wanted.end(), want->begin(), want->end());
    }
    return fitColourMatch(got, wanted);
}

}  // namespace palladion::media
