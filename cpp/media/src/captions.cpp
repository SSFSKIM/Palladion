#include "palladion/media/captions.h"

#include <algorithm>
#include <cstdio>
#include <limits>
#include <string_view>

namespace palladion::media {

namespace {

// UTF-8 as code points; a malformed byte is itself (the text was validated where the package was built).
std::vector<char32_t> decode(std::string_view s) {
    std::vector<char32_t> out;
    for (size_t i = 0; i < s.size();) {
        const auto b = static_cast<unsigned char>(s[i]);
        const int n = b < 0x80 ? 1 : b >> 5 == 6 ? 2 : b >> 4 == 14 ? 3 : b >> 3 == 30 ? 4 : 1;
        char32_t c = n == 1 ? b : b & (0xFFu >> (n + 1));
        if (i + size_t(n) > s.size()) break;
        for (int k = 1; k < n; ++k) c = c << 6 | (static_cast<unsigned char>(s[i + size_t(k)]) & 0x3F);
        out.push_back(c);
        i += size_t(n);
    }
    return out;
}

std::string encode(std::span<const char32_t> cs) {
    std::string o;
    for (char32_t c : cs) {
        if (c < 0x80) o += char(c);
        else if (c < 0x800) o += char(0xC0 | c >> 6), o += char(0x80 | (c & 0x3F));
        else if (c < 0x10000) o += char(0xE0 | c >> 12), o += char(0x80 | (c >> 6 & 0x3F)), o += char(0x80 | (c & 0x3F));
        else
            o += char(0xF0 | c >> 18), o += char(0x80 | (c >> 12 & 0x3F)), o += char(0x80 | (c >> 6 & 0x3F)),
                o += char(0x80 | (c & 0x3F));
    }
    return o;
}

int width(char32_t c) {
    if (c == 0 || (c >= 0x300 && c < 0x370) || (c >= 0x200B && c <= 0x200F) || (c >= 0xFE00 && c <= 0xFE0F)) return 0;
    const bool wide = (c >= 0x1100 && c < 0x1160) || (c >= 0x2E80 && c < 0xA4D0 && c != 0x303F) ||
                      (c >= 0xAC00 && c < 0xD7A4) || (c >= 0xF900 && c < 0xFB00) || (c >= 0xFE30 && c < 0xFE70) ||
                      (c >= 0xFF00 && c < 0xFF61) || (c >= 0xFFE0 && c < 0xFFE7) || (c >= 0x1F300 && c < 0x1F900) ||
                      (c >= 0x20000 && c < 0x3FFFE);
    return wide ? 2 : 1;
}

int width(std::span<const char32_t> cs) {
    int w = 0;
    for (char32_t c : cs) w += width(c);
    return w;
}

constexpr std::u32string_view kClosing = U"\"')]}\u2019\u201D\u300D\u300F\uFF09";
constexpr std::u32string_view kFullWidthMarks = U"\u3002\u3001\uFF01\uFF1F\uFF0C\uFF1B\uFF1A";

enum Break { kWord = 0, kClause = 1, kSentence = 2 };

// What follows a piece that ends in `cs`, seen past closing quotes and brackets.
Break breakAfter(std::span<const char32_t> cs) {
    while (!cs.empty() && kClosing.find(cs.back()) != std::u32string_view::npos) cs = cs.first(cs.size() - 1);
    if (cs.empty()) return kWord;
    static constexpr std::u32string_view kEnds = U".!?\u2026\u3002\uFF01\uFF1F", kPauses = U",;:\u2014\u2013\u3001\uFF0C\uFF1B\uFF1A";
    if (kEnds.find(cs.back()) != std::u32string_view::npos) return kSentence;
    if (kPauses.find(cs.back()) != std::u32string_view::npos) return kClause;
    return kWord;
}

// The smallest thing a line is broken at: a word, or a part of one longer than a line.
struct Piece {
    std::vector<char32_t> text;
    int columns = 0;
    bool space = false;  // a space separates it from the piece before
    int64_t t0 = 0, t1 = 0;
    Break after = kWord;
};

std::vector<Piece> piecesOf(const Utterance& u, int columns) {
    const std::vector<char32_t> text = decode(u.text);
    std::vector<Piece> out;
    for (const SpokenWord& w : u.words) {
        const size_t c0 = std::min<size_t>(w.c0, text.size()), c1 = std::clamp<size_t>(w.c1, c0, text.size());
        const std::span<const char32_t> all(text.data() + c0, c1 - c0);
        const int total = width(all);
        int done = 0;
        for (size_t i = 0; i < all.size();) {
            size_t n = 0;
            int cols = 0;
            size_t punctuation = 0;  // the end of the last clause that fits
            bool ended = false;      // at a mark of a script written without spaces, which always ends a piece
            while (i + n < all.size() && cols + width(all[i + n]) <= columns) {
                cols += width(all[i + n]);
                if (ended && kClosing.find(all[i + n]) == std::u32string_view::npos) break;
                ended |= kFullWidthMarks.find(all[i + n]) != std::u32string_view::npos;
                ++n;
                if (breakAfter(all.subspan(i, n)) != kWord) punctuation = n;
            }
            n = std::max<size_t>(n, 1);
            if (i + n < all.size() && punctuation && !ended) n = punctuation;
            const std::span<const char32_t> part = all.subspan(i, n);
            Piece p;
            p.text.assign(part.begin(), part.end());
            p.columns = width(part);
            p.space = i == 0 && !out.empty();
            const auto at = [&](int c) { return u.start + w.t0 + (total ? (w.t1 - w.t0) * c / total : 0); };
            p.t0 = at(done);
            done += p.columns;
            p.t1 = at(done);
            p.after = breakAfter(part);
            out.push_back(std::move(p));
            i += n;
        }
    }
    return out;
}

int columnsOf(std::span<const Piece> ps) {
    int w = 0;
    for (size_t i = 0; i < ps.size(); ++i) w += ps[i].columns + (i && ps[i].space ? 1 : 0);
    return w;
}

std::string textOf(std::span<const Piece> ps) {
    std::string o;
    for (size_t i = 0; i < ps.size(); ++i) {
        if (i && ps[i].space) o += ' ';
        o += encode(ps[i].text);
    }
    return o;
}

// Where a caption's second line starts: ps.size() for one line, 0 when two lines cannot hold it.
size_t secondLine(std::span<const Piece> ps, int columns) {
    if (columnsOf(ps) <= columns) return ps.size();
    size_t best = 0;
    int cost = std::numeric_limits<int>::max();
    for (size_t k = 1; k < ps.size(); ++k) {
        const int a = columnsOf(ps.first(k)), b = columnsOf(ps.subspan(k));
        if (a > columns || b > columns) continue;
        // Even lines, and rather a break the sentence has: worth a difference of 12 columns.
        const int c = std::abs(a - b) - (ps[k - 1].after != kWord ? 12 : 0);
        if (c < cost) cost = c, best = k;
    }
    return best;
}

}  // namespace

int columnsOf(std::string_view text) { return width(decode(text)); }

std::vector<Caption> captionsOf(std::span<const Utterance> utterances, int64_t videoEnd, const CaptionOptions& o) {
    std::vector<const Utterance*> order;
    for (const Utterance& u : utterances) order.push_back(&u);
    std::stable_sort(order.begin(), order.end(), [](const auto* a, const auto* b) { return a->start < b->start; });
    std::vector<Caption> out;
    for (const Utterance* u : order) {
        const std::vector<Piece> ps = piecesOf(*u, o.columns);
        const size_t n = ps.size();
        // best[i]: the cheapest captions for the pieces from i on, and where the first of them ends.
        std::vector<double> best(n + 1, std::numeric_limits<double>::infinity());
        std::vector<size_t> next(n + 1, n);
        best[n] = 0;
        for (size_t i = n; i-- > 0;) {
            for (size_t j = i + 1; j <= n; ++j) {
                const std::span<const Piece> c(ps.data() + i, j - i);
                // A single piece always stands, so there is always an answer.
                if (j > i + 1 && (secondLine(c, o.columns) == 0 || ps[j - 1].t1 - ps[i].t0 > o.longest)) break;
                double cost = 1;  // fewer captions, all else equal
                if (j < n) {
                    static constexpr double kEnd[] = {3, 1, 0};  // by Break: after a word, a clause, a sentence
                    const double pause = double(ps[j].t0 - ps[j - 1].t1) / kFlicksPerSecond;
                    cost += std::max(0.0, kEnd[ps[j - 1].after] - 3 * std::clamp(pause, 0.0, 1.0));
                }
                for (size_t k = i; k + 1 < j; ++k) {
                    if (ps[k].after == kSentence) cost += 1.5;  // a sentence ends inside it: only to save a caption too short to read
                    // It spans a silence.
                    const double pause = double(ps[k + 1].t0 - ps[k].t1) / kFlicksPerSecond;
                    if (pause > 1) cost += 2 * pause;
                }
                if (ps[j - 1].t1 - ps[i].t0 < o.shortest) cost += 1;  // gone before it is read
                if (cost + best[j] < best[i]) best[i] = cost + best[j], next[i] = j;
            }
        }
        for (size_t i = 0; i < n; i = next[i]) {
            const std::span<const Piece> c(ps.data() + i, next[i] - i);
            Caption cap;
            cap.start = c.front().t0;
            cap.end = std::max(c.back().t1 + o.linger, cap.start + o.shortest);
            const size_t k = secondLine(c, o.columns);
            cap.lines.push_back(textOf(k ? c.first(k) : c));
            if (k && k < c.size()) cap.lines.push_back(textOf(c.subspan(k)));
            out.push_back(std::move(cap));
        }
    }
    // On the file's millisecond grid, where every caption starts after the one before it and in time to be seen: words
    // may share a time (a sign the aligner gave none), and rounding may make two starts one.
    constexpr int64_t kMs = kFlicksPerSecond / 1000;
    const int64_t end = videoEnd / kMs * kMs;
    for (size_t i = 0; i < out.size(); ++i) {
        out[i].start = (out[i].start + kMs / 2) / kMs * kMs;
        out[i].end = (out[i].end + kMs / 2) / kMs * kMs;
        if (i) out[i].start = std::max(out[i].start, out[i - 1].start + kMs);
    }
    for (size_t i = out.size(); i-- > 0;)
        out[i].start = std::max<int64_t>(0, std::min(out[i].start, (i + 1 < out.size() ? out[i + 1].start : end) - kMs));
    for (size_t i = 0; i < out.size(); ++i) {
        const int64_t limit = i + 1 < out.size() ? std::min(end, out[i + 1].start) : end;
        out[i].end = std::max(out[i].start + kMs, std::min(out[i].end, limit));
    }
    return out;
}

std::string webVtt(std::span<const Caption> captions) {
    const auto stamp = [](int64_t ms) {
        char b[32];
        std::snprintf(b, sizeof b, "%02lld:%02lld:%02lld.%03lld", static_cast<long long>(ms / 3600000),
                      static_cast<long long>(ms / 60000 % 60), static_cast<long long>(ms / 1000 % 60),
                      static_cast<long long>(ms % 1000));
        return std::string(b);
    };
    const auto ms = [](int64_t flicks) { return (flicks + 352'800) / 705'600; };
    std::string o = "WEBVTT\n";
    for (const Caption& c : captions) {
        o += "\n" + stamp(ms(c.start)) + " --> " + stamp(ms(c.end)) + "\n";
        for (const std::string& line : c.lines) {
            for (char ch : line) {
                if (ch == '&') o += "&amp;";
                else if (ch == '<') o += "&lt;";
                else if (ch == '>') o += "&gt;";
                else o += ch;
            }
            o += '\n';
        }
    }
    return o;
}

}  // namespace palladion::media
