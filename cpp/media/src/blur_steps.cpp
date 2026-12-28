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
    for (const std::string& t : one.things)
        if (std::ranges::find(to->things, t) == to->things.end()) to->things.push_back(t);
    for (const auto& [first, end] : one.frames) to->frames.emplace_back(first + at, end + at);
    std::ranges::sort(to->frames);
    std::vector<std::pair<int64_t, int64_t>> runs;
    for (const auto& r : to->frames)
        if (!runs.empty() && r.first <= runs.back().second) runs.back().second = std::max(runs.back().second, r.second);
        else runs.push_back(r);
    to->frames = std::move(runs);
}

void putSteps(Facts& facts, const std::vector<BlurSteps>& all) {
    for (size_t i = 0; i < all.size(); ++i) {
        std::string line = std::to_string(all[i].pictures) + "\t";
        for (const auto& [first, end] : all[i].frames)
            line += (line.back() == '\t' ? "" : ",") + std::to_string(first) + "-" + std::to_string(end);
        line += "\t" + plain(all[i].why) + "\t" + plain(all[i].cure);
        for (const std::string& t : all[i].things) line += "\t" + plain(t);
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
        s.things.assign(fields.begin() + 4, fields.end());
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
    std::string things;
    const size_t named = std::min(kNamed, s.things.size()), more = s.things.size() - named;
    for (size_t i = 0; i < named; ++i) things += (!i ? "" : i + 1 == named && !more ? " and " : ", ") + s.things[i];
    if (more) things += " and more like " + std::string(more == 1 ? "it" : "them");
    return "Motion blur drew " + frames + " as " + std::to_string(s.pictures) + " whole pictures" + (many ? " each" : "") + ", because " + s.why +
           (things.empty() ? "" : (s.why == "of" ? " " : ": ") + things) + ". That takes " +
           (s.pictures > 5 ? "several times as long as usual." : "longer than usual.");
}

}  // namespace palladion::media
