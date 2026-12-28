#include "palladion/media/blur_steps.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace palladion::media {
namespace {

constexpr const char* kFact = "blur_steps.";  // and a number

// A fact is one line, and a tab parts its fields.
std::string plain(std::string s) {
    for (char& c : s)
        if (static_cast<unsigned char>(c) < 0x20) c = ' ';
    return s;
}

std::vector<std::string> parted(const std::string& s, char by) {
    std::vector<std::string> out;
    for (size_t at = 0;;) {
        const size_t end = s.find(by, at);
        out.push_back(s.substr(at, end - at));
        if (end == std::string::npos) return out;
        at = end + 1;
    }
}

std::string seconds(int64_t frame, Rate rate) {
    char b[32];
    std::snprintf(b, sizeof b, "%.2f", double(frame) * rate.den / rate.num);
    std::string s = b;
    while (s.back() == '0') s.pop_back();
    if (s.back() == '.') s.pop_back();
    return s;
}

}  // namespace

int64_t BlurSteps::count() const {
    int64_t n = 0;
    for (const auto& [first, end] : frames) n += end - first;
    return n;
}

void addSteps(std::vector<BlurSteps>& all, const BlurSteps& one, int64_t at) {
    auto to = std::ranges::find_if(all, [&](const BlurSteps& s) { return s.why == one.why && s.pictures == one.pictures; });
    if (to == all.end()) to = all.insert(all.end(), {one.why, one.pictures, one.cure, {}, {}});
    for (const BlurThing& t : one.things)
        if (std::ranges::find(to->things, t) == to->things.end()) to->things.push_back(t);
    for (const auto& [first, end] : one.frames) to->frames.emplace_back(first + at, end + at);
    std::ranges::sort(to->frames);
    std::vector<std::pair<int64_t, int64_t>> runs;
    for (const auto& r : to->frames)
        if (!runs.empty() && r.first <= runs.back().second) runs.back().second = std::max(runs.back().second, r.second);
        else runs.push_back(r);
    to->frames = std::move(runs);
}

// "the haze `fog` (scene.py:12)": by its key, or its shader's name.
static std::string named(const std::string& what, const flatbuffers::Vector<flatbuffers::Offset<schema::Node>>& nodes, const schema::Node* n) {
    const auto quoted = [](const flatbuffers::String* t) { return t && t->size() ? "`" + t->str() + "`" : std::string(); };
    std::string out = what, name = quoted(n->key());
    if (const auto* d = n->kind_as_Density()) {
        if (d->shader() < nodes.size())
            if (const auto* shader = nodes.Get(d->shader())->kind_as_Shader()) name = quoted(shader->type_name());
    } else if (const std::string type = quoted(n->type_name()); !type.empty()) {
        out = "the " + type;
    }
    if (!name.empty()) out += " " + name;
    for (;; n = nodes.Get(uint32_t(n->parent()))) {  // what made a part of it is said of the whole
        if (const auto* from = n->provenance(); from && from->file() && from->file()->size())
            return out + " (" + from->file()->str() + ":" + std::to_string(from->line()) + ")";
        if (n->parent() < 0) return out;
    }
}

void nameThings(BlurSteps& s, std::span<const schema::ScenePackage* const> packages) {
    std::vector<BlurThing> all;
    for (const BlurThing& t : s.things) {
        std::string name;
        int found = 0;
        for (size_t k = 0; t.node && k < packages.size(); ++k) {
            const schema::ScenePackage* p = packages[k];
            const auto* nodes = p && p->composition() ? p->composition()->nodes() : nullptr;
            if (!nodes || std::ranges::find(packages.first(k), p) != packages.first(k).end()) continue;
            for (const schema::Node* n : *nodes)
                if (n->id() == t.node) {
                    ++found, name = named(t.what, *nodes, n);
                    break;
                }
        }
        const BlurThing told{found == 1 ? name : t.what, 0};
        if (std::ranges::find(all, told) == all.end()) all.push_back(told);
    }
    s.things = std::move(all);
}

void putSteps(Facts& facts, const std::vector<BlurSteps>& all) {
    for (size_t i = 0; i < all.size(); ++i) {
        std::string line = std::to_string(all[i].pictures) + "\t";
        for (const auto& [first, end] : all[i].frames)
            line += (line.back() == '\t' ? "" : ",") + std::to_string(first) + "-" + std::to_string(end);
        line += "\t" + plain(all[i].why) + "\t" + plain(all[i].cure);
        for (const BlurThing& t : all[i].things) line += "\t" + std::to_string(t.node) + " " + plain(t.what);
        facts[kFact + std::to_string(i)] = std::move(line);
    }
}

std::vector<BlurSteps> stepsOf(const Facts& facts) {
    std::vector<BlurSteps> out;
    for (size_t i = 0;; ++i) {
        const auto it = facts.find(kFact + std::to_string(i));
        if (it == facts.end()) return out;
        const std::vector<std::string> fields = parted(it->second, '\t');
        if (fields.size() < 4) return out;
        BlurSteps& s = out.emplace_back();
        s.pictures = uint32_t(std::strtoul(fields[0].c_str(), nullptr, 10));
        for (const std::string& run : parted(fields[1], ',')) {
            char* rest = nullptr;
            const int64_t first = std::strtoll(run.c_str(), &rest, 10);
            const int64_t end = *rest == '-' ? std::strtoll(rest + 1, nullptr, 10) : first;
            if (end > first) s.frames.emplace_back(first, end);
        }
        s.why = fields[2], s.cure = fields[3];
        for (size_t k = 4; k < fields.size(); ++k) {
            char* rest = nullptr;
            const uint64_t node = std::strtoull(fields[k].c_str(), &rest, 10);
            if (*rest) s.things.push_back({rest + 1, node});
        }
    }
}

std::string framesTold(const BlurSteps& s, Rate rate) {
    constexpr size_t kNamed = 3;
    const auto told = [&](const std::pair<int64_t, int64_t>& r) {
        const bool one = r.second - r.first == 1;
        return std::to_string(r.first) + (one ? "" : "-" + std::to_string(r.second - 1)) + " (" + seconds(r.first, rate) +
               (one ? "" : "-" + seconds(r.second, rate)) + " s)";
    };
    if (s.frames.empty()) return "no frame";
    const int64_t n = s.count();
    if (n == 1) return "frame " + told(s.frames[0]);
    std::string out = std::to_string(n) + " frames, ";
    const size_t named = std::min(kNamed, s.frames.size()), more = s.frames.size() - named;
    for (size_t i = 0; i < named; ++i) out += (!i ? "" : i + 1 == named && !more ? " and " : ", ") + told(s.frames[i]);
    if (more) out += " and " + std::to_string(more) + (more == 1 ? " more stretch" : " more stretches");
    return out + ",";
}

std::string stepsTold(const BlurSteps& s, const std::string& frames, bool many) {
    constexpr size_t kNamed = 3;
    // One without a name goes where its like has one: it is most likely the same, of a chunk or a passage that can't tell.
    std::vector<std::string> all;
    for (const BlurThing& t : s.things)
        if (std::ranges::none_of(s.things, [&](const BlurThing& o) { return o.what.starts_with(t.what + " `") || o.what.starts_with(t.what + " ("); }))
            all.push_back(t.what);
    std::string things;
    const size_t named = std::min(kNamed, all.size()), more = all.size() - named;
    for (size_t i = 0; i < named; ++i) things += (!i ? "" : i + 1 == named && !more ? " and " : ", ") + all[i];
    if (more) things += " and more like " + std::string(more == 1 ? "it" : "them");
    return "Motion blur drew " + frames + " as " + std::to_string(s.pictures) + " whole pictures" + (many ? " each" : "") + ", because " + s.why +
           (things.empty() ? "" : (s.why == "of" ? " " : ": ") + things) + ". That can take " +
           (s.pictures > 5 ? "several times as long as usual." : "longer than usual.");
}

}  // namespace palladion::media
