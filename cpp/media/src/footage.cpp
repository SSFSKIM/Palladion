#include "palladion/media/footage.h"

#include "palladion/ir/footage.h"
#include "palladion/ir/schema.h"
#include "palladion/media/clip.h"
#include "palladion/media/placed_clip.h"
#include "spare.h"

#include <algorithm>
#include <cstring>
#include <deque>
#include <list>
#include <mutex>
#include <stdexcept>

namespace palladion::media {

namespace {

constexpr size_t kStretches = 4;                       // decoders of one clip at once
constexpr int64_t kAhead = 32;                         // a frame this far past a decoder's place is read on to
constexpr uint64_t kKept = uint64_t(192) << 20;        // bytes of decoded planes a stretch keeps behind it, about
constexpr int64_t kKeptLeast = 4, kKeptMost = 48;      // and in frames

// A file's frames for whoever asks, in any order, on any thread.
class Reading {
public:
    explicit Reading(ClipFile f) : file(std::move(f)), kept_(std::clamp(int64_t(kKept / file.frameBytes()), kKeptLeast, kKeptMost)) {}
    const ClipFile file;

    ClipFrame frame(int64_t n) {
        // A stretch may have dropped it already, where others read on meanwhile: then a decoder starts at it.
        for (std::shared_ptr<Stretch> s = stretch(n);; s = fresh(n)) {
            std::lock_guard lock(s->mutex);
            for (const auto& [k, f] : s->had)
                if (k == n) return f;
            if (n < s->next) continue;
            while (true) {
                ClipFrame f;
                std::string error;
                const int64_t k = s->next;
                if (!s->cursor.read(k, &f, &error)) throw std::runtime_error(error);
                ++s->next;
                s->had.push_back({k, f});
                if (int64_t(s->had.size()) > kept_) s->had.pop_front();
                if (k == n) return f;
            }
        }
    }
private:
    // One decoder and the frames it gave last. Whoever wants a frame of it reads on to it, the others wait.
    struct Stretch {
        explicit Stretch(const ClipFile& f) : cursor(f) {}
        std::mutex mutex;
        ClipCursor cursor;
        int64_t next = 0;  // the frame it reads next
        std::deque<std::pair<int64_t, ClipFrame>> had;
    };

    // The stretch that has frame n or comes to it soon, or a new one from there. `next` and `had` are read under its lock,
    // so what is looked at here is `from` and `to`, which only grow while it is read.
    std::shared_ptr<Stretch> stretch(int64_t n) {
        std::lock_guard lock(mutex_);
        for (auto it = stretches_.begin(); it != stretches_.end(); ++it)
            if (n >= it->to - kept_ && n >= it->from && n < it->to + kAhead) {
                it->to = std::max(it->to, n + 1);
                stretches_.splice(stretches_.begin(), stretches_, it);
                return stretches_.front().of;
            }
        auto s = std::make_shared<Stretch>(file);
        s->next = n;
        stretches_.push_front({s, n, n + 1});
        if (stretches_.size() > kStretches) stretches_.pop_back();
        return s;
    }

    std::shared_ptr<Stretch> fresh(int64_t n) {
        auto s = std::make_shared<Stretch>(file);
        s->next = n;
        return s;
    }

    struct Known {
        std::shared_ptr<Stretch> of;
        int64_t from, to;  // the frames it was asked for
    };
    const int64_t kept_;
    std::mutex mutex_;
    std::list<Known> stretches_;  // the one asked last first
};

class Clip {
public:
    Clip(PlacedClip c, ir::FootageClip names, std::filesystem::path blobs)
        : names(std::move(names)), placed_(std::move(c)), blobs_(std::move(blobs)) {}

    const ir::FootageClip names;  // its `file` and `clip` are the package's, and not read here
    uint32_t width() const { return placed_.turned & 1 ? placed_.height : placed_.width; }  // of the picture as it is shown
    uint32_t height() const { return placed_.turned & 1 ? placed_.width : placed_.height; }
    bool opaque() const { return !placed_.alpha; }

    std::shared_ptr<const std::vector<uint8_t>> pixels(int64_t n) {
        std::call_once(opened_, [&] { open(); });
        if (!picture_) throw std::runtime_error(error_);
        const int64_t at = fileFrame(placed_, picture_->file, n);
        ClipFrame f = picture_->frame(at), m;
        std::vector<uint8_t> bright;
        if (matte_) {
            m = matte_->frame(matteFrame(matte_->file, picture_->file, at));
            f.planes.alpha = m.planes.luma;
            if (matte_->file.rgb) bright = brightness(m.planes), f.planes.alpha = {bright.data(), bright.size() / m.planes.height};
            f.planes.alphaBits = m.planes.bits, f.planes.alphaFull = placed_.matte->colour.fullRange;
        }
        f.planes.premultiplied = placed_.premultiplied;
        const std::shared_ptr<Spare::Bytes> out = spare_.take(size_t(width()) * height() * 4);
        toRgba(f.planes, placed_.colour, match_, out->data());
        if (placed_.turned) return upright(*out);
        return out;
    }

private:
    // The picture after its quarter turns, block by block, since a turned row goes down the other's columns.
    std::shared_ptr<const std::vector<uint8_t>> upright(const std::vector<uint8_t>& from) {
        const size_t w = placed_.width, h = placed_.height, to = width();
        const std::shared_ptr<Spare::Bytes> out = spare_.take(from.size());
        constexpr size_t kBlock = 32;
        for (size_t top = 0; top < h; top += kBlock)
            for (size_t left = 0; left < w; left += kBlock)
                for (size_t y = top; y < std::min(top + kBlock, h); ++y)
                    for (size_t x = left; x < std::min(left + kBlock, w); ++x) {
                        const size_t at = placed_.turned == 1 ? x * to + (h - 1 - y) : placed_.turned == 2 ? (h - 1 - y) * to + (w - 1 - x) : (w - 1 - x) * to + y;
                        std::memcpy(out->data() + 4 * at, from.data() + 4 * (y * w + x), 4);
                    }
        return out;
    }

    void open() {
        std::optional<ClipFile> file = openClip(placed_, blobs_, &error_), matte;
        if (!file) return;
        if (placed_.matte && !(matte = openClip(*placed_.matte, blobs_, &error_))) return;
        const std::optional<ColourMatch> m = colourMatch(placed_, *file, blobs_, &error_);
        if (!m) return;
        match_ = *m;
        if (matte) matte_.emplace(std::move(*matte));
        picture_.emplace(std::move(*file));
    }

    const PlacedClip placed_;
    const std::filesystem::path blobs_;
    std::once_flag opened_;
    std::optional<Reading> picture_, matte_;  // the first once all is open
    std::string error_;
    ColourMatch match_ = kNoMatch;
    Spare spare_{4};  // of finished pictures
};

class Footage final : public ir::PictureSource {
public:
    std::vector<std::unique_ptr<Clip>> clips;

    std::optional<Extent> extent(const ir::Hash& name) const override {
        const auto [c, n] = find(name);
        return c ? std::optional(Extent{c->width(), c->height(), c->opaque()}) : std::nullopt;
    }
    std::shared_ptr<const std::vector<uint8_t>> pixels(const ir::Hash& name) const override {
        const auto [c, n] = find(name);
        if (!c) throw std::runtime_error("picture " + name.hex() + " is of no video of this package");
        return c->pixels(n);
    }

private:
    std::pair<Clip*, int64_t> find(const ir::Hash& name) const {
        for (const auto& c : clips)
            if (const auto n = c->names.frame_of(name)) return {c.get(), *n};
        return {nullptr, 0};
    }
};

}  // namespace

std::shared_ptr<const ir::PictureSource> openFootage(std::span<const schema::ScenePackage* const> packages, const std::filesystem::path& blobs) {
    auto out = std::make_shared<Footage>();
    for (const schema::ScenePackage* p : packages) {
        const auto* nodes = p->composition() ? p->composition()->nodes() : nullptr;
        for (uint32_t i = 0; nodes && i < nodes->size(); ++i) {
            const schema::Footage* f = nodes->Get(i)->kind_as_Footage();
            const std::optional<ir::FootageClip> names = f && !f->view() ? ir::footage_of(*p, *f) : std::nullopt;
            if (!names || std::any_of(out->clips.begin(), out->clips.end(), [&](const auto& c) { return c->names.name == names->name; })) continue;
            out->clips.push_back(std::make_unique<Clip>(placedClip(*p, *names), *names, blobs));
        }
    }
    if (out->clips.empty()) return nullptr;
    return out;
}

}  // namespace palladion::media
