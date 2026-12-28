#include "make_way.h"

#include "loudness.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace palladion::media {

namespace {

constexpr size_t kHop = kMixRate / 10;

// Down over half a second, there a tenth before the first of what it makes way for, and back over a second and a half from
// three tenths after the last. In a pause of under three seconds it stays down: it would hardly be back before it left again.
constexpr size_t kDown = 5, kBefore = 1, kAfter = 3, kBack = 15, kPause = 30;
static_assert(kPause > kAfter + kBack + kBefore + kDown);
constexpr size_t kAround = 15;     // each side of a moment, over which it is measured there and evened out
constexpr double kOwnShape = 3;    // LU that a moment may be louder than the passage
constexpr double kNotThere = 20;   // LU under the loudness of the group in front
constexpr double kLeast = 0.5;     // dB

double lufs(double energy) { return energy > 0 ? -0.691 + 10 * std::log10(energy / double(kHop)) : -1e9; }

std::vector<std::pair<size_t, size_t>> passagesOf(std::span<const double> front, double from) {
    std::vector<std::pair<size_t, size_t>> out;
    size_t heard = 0;  // tenths of the last one that hold something
    for (size_t h = 0; h < front.size(); ++h) {
        if (lufs(front[h]) <= from) continue;
        if (out.empty() || h - out.back().second >= kPause) {
            if (!out.empty() && heard < 2) out.pop_back();  // a click is nobody speaking
            out.emplace_back(h, h), heard = 0;
        }
        out.back().second = h + 1, ++heard;
    }
    if (!out.empty() && heard < 2) out.pop_back();
    return out;
}

// Each value the largest, or the mean, of those around it.
std::vector<double> around(const std::vector<double>& v, bool largest) {
    std::vector<double> out(v.size());
    for (size_t i = 0; i < v.size(); ++i) {
        const auto from = v.begin() + long(i - std::min(i, kAround)), to = v.begin() + long(std::min(v.size(), i + kAround + 1));
        double sum = 0;
        for (auto x = from; x != to; ++x) sum += *x;
        out[i] = largest ? *std::max_element(from, to) : sum / double(to - from);
    }
    return out;
}

}  // namespace

MakingWay makeWay(std::span<const double> front, std::span<const double> behind, double under) {
    MakingWay out;
    const size_t n = std::min(front.size(), behind.size());
    front = front.first(n), behind = behind.first(n);
    const double speaks = integrated(front);
    if (speaks < -1e8) return out;
    for (const auto& [first, end] : passagesOf(front, std::max(speaks - kNotThere, -70.0))) {
        // A block of the measure is four tenths: a shorter passage is measured with what is beside it.
        const size_t short_by = end - first < 4 ? 4 - (end - first) : 0, a = first - std::min(first, short_by / 2);
        const size_t count = std::min(n - a, std::max(end - a, size_t(4)));
        MakingWay::Passage p{.first = first, .end = end, .front = integrated(front.subspan(a, count)), .behind = integrated(behind.subspan(a, count))};
        if (p.front < -1e8) p.front = speaks;
        if (p.behind < -1e8) continue;
        const double allowed = p.front - under, whole = std::max(0.0, p.behind - allowed);
        std::vector<double> held = around({behind.begin() + long(first), behind.begin() + long(end)}, false);
        for (double& x : held) x = std::max(whole, lufs(x) - allowed - kOwnShape);
        // The largest around each moment and then the mean around it: at least what the moment itself needs, and no step.
        held = around(around(held, true), false);
        p.lowered = std::ranges::max(held);
        if (p.lowered < kLeast) continue;
        if (out.decibels.empty()) out.decibels.assign(n + 1, 0.0f);
        const auto down = [&](size_t at, double db) { out.decibels[at] = std::min(out.decibels[at], float(-db)); };
        for (size_t h = first; h < end; ++h) down(h, held[h - first]), down(h + 1, held[h - first]);
        const auto part = [](size_t k, size_t of) { return 0.5 + 0.5 * std::cos(std::numbers::pi * double(k) / double(of)); };
        for (size_t k = 1; k < kBefore + kDown && k <= first; ++k) down(first - k, held.front() * part(k - std::min(k, kBefore), kDown));
        for (size_t k = 1; k < kAfter + kBack && end + k <= n; ++k) down(end + k, held.back() * part(k - std::min(k, kAfter), kBack));
        out.passages.push_back(p);
    }
    return out;
}

}  // namespace palladion::media
