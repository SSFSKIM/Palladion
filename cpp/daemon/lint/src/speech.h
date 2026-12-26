// The scene's spoken words on its timeline (package.fbs NarrationClip): what the storyboard writes
// beside the pictures.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/ir/schema.h"

namespace palladion::daemon::lint {

// 1:02.3
inline std::string clock(double seconds) {
  const auto tenths = static_cast<long long>(seconds * 10 + 1e-6);
  char b[48];
  std::snprintf(b, sizeof b, "%lld:%02lld.%lld", tenths / 600, tenths / 10 % 60, tenths % 10);
  return b;
}

struct Speech {
  struct Word {
    std::int64_t t0, t1;     // Flicks of the scene
    std::size_t from, to;    // bytes of the clip's text, to the next word: its punctuation with it
    std::string_view word;   // without what follows it
  };
  struct Clip {
    std::uint32_t interval;
    std::int64_t start, end;  // Flicks of the scene: the audio's
    bool measured;            // the words' times, as against estimated ones
    std::string_view text;
    std::vector<Word> words;
  };
  std::vector<Clip> clips;  // by start

  Speech(const schema::ScenePackage& pkg, auto&& frame_start) {
    const auto* all = pkg.composition()->narrations();
    const auto* solved = pkg.baked() ? pkg.baked()->solved() : nullptr;
    if (!all || !solved) return;
    for (const schema::NarrationClip* n : *all) {
      const std::int64_t start = frame_start(solved->Get(n->interval())->start());
      Clip c{n->interval(), start, start + n->duration(), n->cue_grade(), n->text() ? n->text()->string_view() : "", {}};
      std::vector<std::size_t> at;  // the byte each code point starts at, then the end
      for (std::size_t k = 0; k < c.text.size(); ++k)
        if ((static_cast<unsigned char>(c.text[k]) & 0xC0) != 0x80) at.push_back(k);
      at.push_back(c.text.size());
      if (const auto* words = n->words())
        for (std::uint32_t k = 0; k < words->size(); ++k) {
          const schema::SpokenWord& w = *words->Get(k);
          const std::size_t from = at[w.c0()], to = k + 1 < words->size() ? at[words->Get(k + 1)->c0()] : c.text.size();
          c.words.push_back({start + w.t0(), start + w.t1(), from, to, c.text.substr(from, at[w.c1()] - from)});
        }
      clips.push_back(std::move(c));
    }
    std::stable_sort(clips.begin(), clips.end(), [](const Clip& a, const Clip& b) { return a.start < b.start; });
  }

  bool has_words() const {
    return std::any_of(clips.begin(), clips.end(), [](const Clip& c) { return !c.words.empty(); });
  }

  // Whether any clip's words were timed from its audio; a rehearsal's are all estimated.
  bool measured() const {
    return std::any_of(clips.begin(), clips.end(), [](const Clip& c) { return c.measured; });
  }

  // The words that begin in [from, to), in the order of the text and as written there. Their times
  // need not ascend.
  std::string between(std::int64_t from, std::int64_t to) const {
    std::string out;
    for (const Clip& c : clips) {
      auto in = [&](const Word& w) { return w.t0 >= from && w.t0 < to; };
      for (auto a = std::find_if(c.words.begin(), c.words.end(), in); a != c.words.end();) {
        const auto b = std::find_if_not(a, c.words.end(), in);
        std::string_view said = c.text.substr(a->from, std::prev(b)->to - a->from);
        while (!said.empty() && (said.back() == ' ' || said.back() == '\n')) said.remove_suffix(1);
        (out += out.empty() ? "" : " ") += said;
        a = std::find_if(b, c.words.end(), in);
      }
    }
    return out;
  }

  // Where a silence lies among the words: `, after "worked beside it" and before "It has never"`. Empty where no word's time is known.
  std::string around(std::int64_t from, std::int64_t to) const {
    std::vector<const Word*> before, after;  // three of each, by time
    for (const Clip& c : clips)
      for (const Word& w : c.words) (w.t1 <= from ? before : after).push_back(&w);
    std::erase_if(after, [&](const Word* w) { return w->t0 < to; });
    const auto by_time = [](const Word* a, const Word* b) { return a->t0 < b->t0; };
    std::stable_sort(before.begin(), before.end(), by_time), std::stable_sort(after.begin(), after.end(), by_time);
    if (before.size() > 3) before.erase(before.begin(), before.end() - 3);
    if (after.size() > 3) after.resize(3);
    const auto quoted = [](const char* where, const std::vector<const Word*>& words) {
      std::string out;
      for (const Word* w : words) out += (out.empty() ? "" : " ") + std::string(w->word);
      return out.empty() ? out : std::string(where) + "\"" + out + "\"";
    };
    const std::string a = quoted("after ", before), b = quoted("before ", after);
    return a.empty() && b.empty() ? "" : ", " + a + (a.empty() || b.empty() ? "" : " and ") + b;
  }

  // The word being said at `t`, of several the one begun last, or none.
  const Word* at(std::int64_t t) const {
    const Word* out = nullptr;
    for (const Clip& c : clips)
      for (const Word& w : c.words)
        if (w.t0 <= t && t < w.t1 && (!out || w.t0 >= out->t0)) out = &w;
    return out;
  }
};

}  // namespace palladion::daemon::lint
