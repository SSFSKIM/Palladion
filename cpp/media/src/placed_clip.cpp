#include "palladion/media/placed_clip.h"

#include "palladion/ir/schema.h"

#include <algorithm>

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
    ir::FootageClip c;
    c.name = name;
    return c.picture(source);
}

// What the package says of a file.
static PlacedClip fileOf(const schema::ScenePackage& p, const schema::ClipFile& f) {
    PlacedClip x;
    x.timing.frames = f.frames();
    if (f.rate()) x.timing.rate = {uint32_t(f.rate()->num()), uint32_t(f.rate()->den())};
    x.colour = {f.primaries(), f.transfer(), f.matrix(), f.full_range(), f.chroma_location()};
    x.width = f.width(), x.height = f.height();
    x.turned = f.turned(), x.uneven = f.uneven();
    x.alpha = f.alpha() != schema::ClipAlpha::None, x.premultiplied = f.alpha() == schema::ClipAlpha::Premultiplied;
    x.blob = digestOf(p, f.blob());
    if (f.matte()) x.matte = std::make_shared<const PlacedClip>(fileOf(p, *f.matte()));
    return x;
}

PlacedClip placedClip(const schema::ScenePackage& p, const ir::FootageClip& f) {
    PlacedClip x = fileOf(p, *f.file);
    x.key = f.clip && f.clip->key() ? f.clip->key()->str() : "";
    x.first = f.first;
    x.timing = {f.cadence.frames, {f.cadence.num, f.cadence.den}, f.cadence.slot, {f.cadence.master_num, f.cadence.master_den}, f.cadence.pinned};
    if (f.clip) x.opening = digestOf(p, f.clip->first()), x.ending = digestOf(p, f.clip->last());
    x.name = f.name;
    return x;
}

std::vector<PlacedClip> placedClips(const schema::ScenePackage& p) {
    std::vector<PlacedClip> out;
    const auto* clips = p.composition() ? p.composition()->generated() : nullptr;
    for (uint32_t i = 0; clips && i < clips->size(); ++i)
        if (const auto f = ir::footage_of(p, i); f && f->cadence.slot > 0) out.push_back(placedClip(p, *f));
    return out;
}

static int64_t frameNear(const ClipFile& f, double seconds) {
    // Its own times have six decimals: one that is as near as the frame before by less than that is not nearer.
    const double at = f.times[0] + seconds;
    const auto next = std::lower_bound(f.times.begin(), f.times.end(), at);
    if (next == f.times.end()) return f.frames - 1;
    const int64_t k = next - f.times.begin();
    return k > 0 && at - f.times[size_t(k - 1)] <= *next - at + 2e-6 ? k - 1 : k;
}
int64_t fileFrame(const PlacedClip& c, const ClipFile& f, int64_t n) {
    return c.uneven ? frameNear(f, double(n) * c.timing.rate.den / c.timing.rate.num) : n;
}
int64_t matteFrame(const ClipFile& matte, const ClipFile& of, int64_t k) { return frameNear(matte, of.times[size_t(k)] - of.times[0]); }

std::optional<ClipFile> openClip(const PlacedClip& c, const std::filesystem::path& blobs, std::string* error) {
    const auto refuse = [&](const std::string& why) {
        if (error) *error = "clip \"" + c.key + "\": " + why;
        return std::nullopt;
    };
    if (const std::string why = validate(c.colour); !why.empty()) return refuse(why);
    std::string why;
    std::optional<ClipFile> f = openClip(pathOf(blobs, c.blob).string(), &why);
    if (!f) return refuse(why);
    if (f->rgb != (c.colour.matrix == 0)) return refuse("the file " + f->file + (f->rgb ? " holds red, green and blue, and the package says luma and colour" : " holds luma and colour, and the package says red, green and blue"));
    // Who asks for no alpha of its own has the picture as it is without.
    const bool own = c.alpha && !c.matte;
    if (own && !f->alpha && f->codec != "hevc") return refuse("the file " + f->file + " has no alpha, and the package says that it has");
    f->alpha = own;
    if (!f->even && !c.uneven) return refuse("the frames of the file " + f->file + " are not evenly spaced, and the package says that they are");
    if (f->turned != c.turned)
        return refuse("the file " + f->file + " is to be shown turned by " + std::to_string(f->turned) + " quarters, and the package says " + std::to_string(c.turned));
    if (f->width != c.width || f->height != c.height ||
        (!c.uneven && (f->frames != c.timing.frames || uint64_t(f->rate.num) * c.timing.rate.den != uint64_t(c.timing.rate.num) * f->rate.den)))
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
        if (!want || !cursor.read(fileFrame(c, file, end ? c.timing.frames - 1 : 0), &frame, error)) return std::nullopt;
        const std::vector<float> have = toRgb(frame.planes, c.colour);
        got.insert(got.end(), have.begin(), have.end());
        wanted.insert(wanted.end(), want->begin(), want->end());
    }
    return fitColourMatch(got, wanted);
}

}  // namespace palladion::media
