#include "palladion/media/pictures.h"

#include "palladion/ir/picture_file.h"
#include "palladion/ir/schema.h"
#include "palladion_vector.h"

#include <algorithm>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <iterator>
#include <list>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <thread>

namespace palladion::media {
namespace {

using Pixels = std::shared_ptr<const std::vector<uint8_t>>;
// How many are read ahead, and side by side: a PNG of 4K takes a processor 90 ms, and so many frames want one in each.
size_t ahead() { return std::clamp<size_t>(std::thread::hardware_concurrency() / 2, 1, 8); }

struct Box {
    uint32_t left = 0, top = 0, width = 0, height = 0;
    bool operator==(const Box&) const = default;
    size_t bytes() const { return size_t(width) * height * 4; }
    Box with(const Box& o) const {
        const uint32_t l = std::min(left, o.left), t = std::min(top, o.top);
        return {l, t, std::max(left + width, o.left + o.width) - l, std::max(top + height, o.top + o.height) - t};
    }
};

ir::Hash digestOf(const schema::ImageData& image) {
    ir::Hash h;
    std::copy(image.file()->bytes()->begin(), image.file()->bytes()->end(), h.bytes.begin());
    return h;
}

std::vector<uint8_t> read(std::span<const uint8_t> file, const Box& box) {
    std::vector<uint8_t> pixels(box.bytes());
    if (pld_vector_read_picture(file.data(), file.size(), box.left, box.top, box.width, box.height, pixels.data(), pixels.size()) != PLD_VEC_OK)
        throw std::runtime_error("it is no picture that has " + std::to_string(box.width) + " x " + std::to_string(box.height) + " pixels from " +
                                 std::to_string(box.left) + ", " + std::to_string(box.top) + " on");
    return pixels;
}

// Calls `visit` with the resource and the name of every picture that is a file, and the node that shows it.
void eachFile(const ir::Container& of, const std::function<void(const schema::ImageData&, const ir::Hash& name, const schema::Node&)>& visit) {
    const auto* nodes = of.package() && of.package()->composition() ? of.package()->composition()->nodes() : nullptr;
    for (uint32_t i = 0; nodes && i < nodes->size(); ++i) {
        const auto* paint = nodes->Get(i)->kind_as_ImagePaint();
        if (!paint || !paint->data() || paint->data()->index() >= of.resources.size()) continue;
        const auto bytes = of.resource(paint->data()->index());
        flatbuffers::Verifier verifier(bytes.data(), bytes.size(), {.max_depth = 64, .max_tables = 16, .max_size = FLATBUFFERS_MAX_BUFFER_SIZE});
        if (bytes.empty() || !verifier.VerifyBuffer<schema::ImageData>(nullptr)) continue;
        const auto* image = flatbuffers::GetRoot<schema::ImageData>(bytes.data());
        if (image->file()) visit(*image, ir::picture_file_name(of.resources[paint->data()->index()].hash), *nodes->Get(i));
    }
}

// What the package's blobs are called, those that have a name.
std::map<ir::Hash, const flatbuffers::String*> namesOf(const schema::ScenePackage& p) {
    std::map<ir::Hash, const flatbuffers::String*> out;
    for (uint32_t i = 0; p.blobs() && i < p.blobs()->size(); ++i) {
        const auto& b = *p.blobs()->Get(i);
        if (!b.name() || !b.digest()) continue;
        ir::Hash h;
        std::copy(b.digest()->bytes()->begin(), b.digest()->bytes()->end(), h.bytes.begin());
        out.emplace(h, b.name());
    }
    return out;
}

std::string saidOf(const flatbuffers::String* name, const schema::Node& shown) {
    std::string out = name ? "\"" + name->str() + "\"" : "a picture";
    if (const auto* at = shown.provenance(); at && at->file()) out += " (" + at->file()->str() + ":" + std::to_string(at->line()) + ")";
    return out;
}

// An error of a file's, with what it is of behind the error's code, where it has one.
std::runtime_error of(const std::string& said, const std::string& why) {
    const size_t code = why.find(": ");
    if (code != why.npos && code > 0 && std::all_of(why.begin(), why.begin() + std::ptrdiff_t(code), [](char c) { return (c >= 'A' && c <= 'Z') || c == '_'; }))
        return std::runtime_error(why.substr(0, code + 2) + "the picture " + said + ": " + why.substr(code + 2));
    return std::runtime_error("the picture " + said + ": " + why);
}

class Pictures final : public ir::PictureSource {
public:
    Pictures(std::span<const ir::Container* const> packages, std::shared_ptr<const ir::Blobs> blobs, std::shared_ptr<const ir::PictureSource> others, size_t most)
        : blobs_(std::move(blobs)), others_(std::move(others)), most_(most) {
        for (const ir::Container* package : packages) add(*package);
        begun_.resize(turn_.size()), read_.resize(turn_.size());
    }
    ~Pictures() override {
        std::unique_lock lock(mutex_);
        ended_ = true;
        some_.notify_all();
        lock.unlock();
        for (std::thread& t : readers_) t.join();
    }
    bool empty() const { return pictures_.empty(); }

    std::optional<Extent> extent(const ir::Hash& name) const override {
        if (const auto it = pictures_.find(name); it != pictures_.end()) return Extent{it->second.box.width, it->second.box.height, it->second.opaque};
        return others_ ? others_->extent(name) : std::nullopt;
    }
    Pixels pixels(const ir::Hash& name) const override {
        const auto it = pictures_.find(name);
        if (it == pictures_.end()) {
            if (!others_) throw std::runtime_error("picture " + name.hex() + " is of no video of this package");
            return others_->pixels(name);
        }
        const Box& box = it->second.box;
        const File& file = files_.at(it->second.file);
        const Pixels all = pixels(it->second.file, file);
        if (box == file.read) return all;
        auto part = std::make_shared<std::vector<uint8_t>>(box.bytes());
        for (size_t y = 0; y < box.height; ++y)
            std::memcpy(part->data() + 4 * y * box.width, all->data() + 4 * ((box.top - file.read.top + y) * file.read.width + box.left - file.read.left), size_t(4) * box.width);
        return part;
    }

private:
    struct File {
        std::string said;
        Box read;         // what its pictures show of it, together
        size_t at = 0;    // in turn_
    };
    struct Picture {
        ir::Hash file;
        Box box;
        bool opaque = false;
    };

    void add(const ir::Container& package) {
        for (const PictureFile& f : pictureFiles(package)) {
            if (files_.contains(f.sha256)) continue;
            if (!blobs_) throw of(f.said, "it is a file, and no blob store was given to read it from");
            try {
                blobs_->open(f.sha256, false);
            } catch (const std::runtime_error& e) {
                throw of(f.said, e.what());
            }
            files_[f.sha256] = {f.said, {}, turn_.size()};
            turn_.push_back(f.sha256);
        }
        eachFile(package, [&](const schema::ImageData& image, const ir::Hash& name, const schema::Node&) {
            const Box box{image.left(), image.top(), image.width(), image.height()};
            File& file = files_.at(digestOf(image));
            if (!pictures_.try_emplace(name, Picture{digestOf(image), box, image.opaque()}).second) return;
            file.read = file.read.bytes() ? file.read.with(box) : box;
        });
    }

    struct Reading {
        ir::Hash sha256;
        std::promise<Pixels> made;
    };

    Pixels pixels(const ir::Hash& sha256, const File& file) const {
        std::optional<Reading> mine;
        std::shared_future<Pixels> there;
        {
            std::lock_guard lock(mutex_);
            if (const auto it = kept_.find(sha256); it == kept_.end()) {
                mine = begin(sha256);
                read_[file.at] = true;
            } else {
                read_[file.at] = it->second.ahead;
                order_.splice(order_.begin(), order_, it->second.used);
                if (std::exchange(it->second.ahead, false)) ahead_ -= file.read.bytes();
                if (const auto next = std::ranges::find(next_, sha256, &Reading::sha256); next != next_.end()) mine = std::move(*next), next_.erase(next);
            }
            there = kept_.at(sha256).pixels;
            readAhead(file.at);
        }
        if (mine) make(std::move(*mine));
        return there.get();
    }

    Reading begin(const ir::Hash& sha256) const {  // under the lock
        Reading r{sha256, {}};
        order_.push_front(sha256), begun_[files_.at(sha256).at] = true;
        kept_[sha256] = {r.made.get_future().share(), order_.begin()};
        return r;
    }

    void make(Reading r) const {
        const File& file = files_.at(r.sha256);
        try {
            const auto held = blobs_->open(r.sha256);
            auto pixels = std::make_shared<const std::vector<uint8_t>>(read(held.bytes, file.read));
            r.made.set_value(pixels);
            keep(r.sha256, pixels->size());
        } catch (const std::exception& e) {
            r.made.set_exception(std::make_exception_ptr(of(file.said, e.what())));
        }
    }

    // Under the lock. The paintings of an animation are shown in the order in which the package has them: where the one before `at` was asked for
    // too, the next ones are read on threads of their own, so that a new one in each frame doesn't keep the frame waiting. Who asks for one that
    // no thread has begun reads it itself. When an animation comes round, what is drawn of its paintings mostly lies with whoever draws them, so
    // those that were read once are read ahead again only where two in a row had to be. And no more than half of what is kept here lies there
    // unasked, or they would push out one another.
    void readAhead(size_t at) const {
        if (!at || !kept_.contains(turn_[at - 1])) return;
        const bool again = read_[at] && read_[at - 1];
        for (size_t k = at + 1; k < turn_.size() && k <= at + ahead(); ++k) {
            if (kept_.contains(turn_[k]) || (begun_[k] && !again)) continue;
            const size_t bytes = files_.at(turn_[k]).read.bytes();
            if (ahead_ + bytes > most_ / 2) break;
            next_.push_back(begin(turn_[k]));
            kept_.at(turn_[k]).ahead = true, ahead_ += bytes;
        }
        while (readers_.size() < std::min(next_.size(), ahead())) readers_.emplace_back([this] { readers(); });
        if (!next_.empty()) some_.notify_all();
    }

    void readers() const {
        for (std::unique_lock lock(mutex_);;) {
            some_.wait(lock, [&] { return ended_ || !next_.empty(); });
            if (ended_) return;
            Reading r = std::move(next_.front());
            next_.pop_front();
            lock.unlock();
            make(std::move(r));
            lock.lock();
        }
    }

    // One that is read by now is held to the limit, with the others that are: who asks for one that isn't always finds it.
    void keep(const ir::Hash& sha256, size_t bytes) const {
        std::vector<std::shared_future<Pixels>> gone;  // freed outside the lock
        std::lock_guard lock(mutex_);
        kept_.at(sha256).bytes = bytes, held_ += bytes;
        for (auto at = order_.end(); held_ > most_ && at != order_.begin();) {
            const auto old = kept_.find(*--at);
            if (!old->second.bytes || old->first == sha256) continue;
            held_ -= old->second.bytes;
            if (old->second.ahead) ahead_ -= old->second.bytes;
            gone.push_back(std::move(old->second.pixels));
            kept_.erase(old), at = order_.erase(at);
        }
    }

    const std::shared_ptr<const ir::Blobs> blobs_;
    const std::shared_ptr<const ir::PictureSource> others_;
    const size_t most_;
    std::map<ir::Hash, File> files_;        // by their digests
    std::vector<ir::Hash> turn_;            // the files, in the order of the nodes that show them
    std::map<ir::Hash, Picture> pictures_;  // by their names
    struct Kept {
        std::shared_future<Pixels> pixels;
        std::list<ir::Hash>::iterator used;
        size_t bytes = 0;    // 0: not read yet
        bool ahead = false;  // nobody has asked for it yet
    };
    mutable std::mutex mutex_;
    mutable std::map<ir::Hash, Kept> kept_;
    mutable std::list<ir::Hash> order_;  // the last asked for first
    mutable size_t held_ = 0, ahead_ = 0;  // by all; by those that nobody has asked for yet
    // By turn_: whether it was ever read; and whether it had to be for who asked for it last.
    mutable std::vector<bool> begun_, read_;
    mutable std::deque<Reading> next_;  // begun by none yet
    mutable std::condition_variable some_;
    mutable std::vector<std::thread> readers_;
    bool ended_ = false;
};

class UsualBlobs final : public ir::Blobs {
public:
    Held open(const ir::Hash& sha256, bool whole) const override {
        const std::string hex = sha256.hex();
        const std::filesystem::path path = root_ / "sha256" / hex.substr(0, 2) / hex;
        std::ifstream f(path, std::ios::binary);
        if (!f) throw std::runtime_error("LOCK_BLOB_MISSING: blob sha256:" + hex + " is not in the store at " + root_.string());
        if (!whole) return {};
        f.seekg(0, std::ios::end);
        auto bytes = std::make_shared<std::vector<uint8_t>>(size_t(std::max<std::streamoff>(f.tellg(), 0)));
        f.seekg(0);
        if (!f.read(reinterpret_cast<char*>(bytes->data()), std::streamsize(bytes->size())))
            throw std::runtime_error("LOCK_BLOB_MISSING: blob sha256:" + hex + " could not be read from the store at " + root_.string());
        return {*bytes, bytes};
    }

private:
    static std::filesystem::path root() {
        const auto env = [](const char* name) { const char* v = std::getenv(name); return std::filesystem::path(v ? v : ""); };
        if (const auto r = env("PALLADION_BLOB_ROOT"); !r.empty()) return r;
        if (const auto home = env("PALLADION_HOME"); !home.empty()) return home / "blobs";
        const auto data = env("XDG_DATA_HOME");
        return (data.empty() ? env("HOME") / ".local/share" : data) / "palladion/blobs";
    }
    const std::filesystem::path root_ = root();
};

}  // namespace

std::vector<PictureFile> pictureFiles(const ir::Container& package) {
    std::vector<PictureFile> out;
    std::set<ir::Hash> known;
    std::optional<std::map<ir::Hash, const flatbuffers::String*>> names;
    eachFile(package, [&](const schema::ImageData& image, const ir::Hash&, const schema::Node& shown) {
        const ir::Hash h = digestOf(image);
        if (!known.insert(h).second) return;
        if (!names) names = namesOf(*package.package());
        const auto it = names->find(h);
        out.push_back({h, saidOf(it == names->end() ? nullptr : it->second, shown)});
    });
    return out;
}

std::shared_ptr<const ir::PictureSource> openPictures(std::span<const ir::Container* const> packages, std::shared_ptr<const ir::Blobs> blobs, std::shared_ptr<const ir::PictureSource> others, size_t most) {
    auto out = std::make_shared<Pictures>(packages, std::move(blobs), others, most);
    return out->empty() ? others : out;
}

std::shared_ptr<const ir::Blobs> usualBlobs() { return std::make_shared<const UsualBlobs>(); }

}  // namespace palladion::media
