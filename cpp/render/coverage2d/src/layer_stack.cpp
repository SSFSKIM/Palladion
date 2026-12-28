#include "layer_stack.h"

#include <algorithm>
#include <bit>
#include <stdexcept>

#include "palladion/render/coverage2d/transfer.h"
#include "palladion/scene/compose.h"

namespace palladion::render::coverage2d {
namespace {

constexpr float kLight[3] = {13933 * 0x1p-16f, 46871 * 0x1p-16f, 4732 * 0x1p-16f};  // coverage2d_levels.slang's luminanceOf

constexpr bool takes_one_factor(schema::BlendMode mode) { return mode == schema::BlendMode::Normal || mode == schema::BlendMode::Plus; }

// By draw: whether it is a layer that can be laid; one of the others; or neither, since it shows nothing. And what lets
// through a group that is laid: its clip, or its mask.
enum What : uint8_t { Nothing, Layer, Other, Matte };

struct Cut {
  const scene::OverlayStep& s;
  const std::vector<Seen>& seen;
  std::vector<char> laid;  // by group
  std::vector<What> what;
  size_t bar = 0;  // up to here one of the others takes more than a factor of what lies below
  struct Run {
    size_t first, last;  // of draws with none between that is laid
  };
  struct Piece {
    LayerStack::Piece::Kind kind;
    size_t at;  // the draw it begins with, or the group
  };
  std::vector<Run> runs;
  std::vector<Piece> pieces;  // the lowest first, a layer being none

  bool layer(size_t i) const {
    const scene::Draw2& d = *s.draws[i];
    return seen[i].view && d.blend == schema::BlendMode::Normal && seen[i].view->shows() && d.color[3] * d.opacity > 0 && scene::composed_shows(d, s.header);
  }
  size_t content_end(const scene::DrawGroup& g) const { return g.mask == schema::MaskKind::None ? g.last : g.mask_first; }

  // The groups that can be laid, whatever lies about them.
  void find_groups() {
    laid.assign(s.groups.size(), 0);
    std::vector<size_t> around;
    for (size_t k = 0; k < s.groups.size(); ++k) {
      const scene::DrawGroup& g = s.groups[k];
      while (!around.empty() && s.groups[around.back()].last <= g.first) around.pop_back();
      const auto outer = around.empty() ? std::optional<size_t>() : around.back();
      around.push_back(k);
      const size_t first = g.first + g.clipped, last = content_end(g);
      if (outer && (!laid[*outer] || g.first >= content_end(s.groups[*outer]))) continue;
      if (around.size() > kMostLaid || g.blend != schema::BlendMode::Normal || !(g.opacity > 0) || (g.clipped && !g.isolated()) || last <= first ||
          (g.mask != schema::MaskKind::None && g.last <= last))
        continue;
      bool one_factor = true;
      size_t at = first;
      for (size_t j = k + 1; j < s.groups.size() && s.groups[j].first < last && one_factor; ++j) {
        const scene::DrawGroup& in = s.groups[j];
        if (in.first < at || !in.isolated()) continue;
        for (; at < in.first; ++at) one_factor = one_factor && takes_one_factor(s.draws[at]->blend);
        one_factor = one_factor && takes_one_factor(in.blend);
        at = in.last;
      }
      for (; at < last; ++at) one_factor = one_factor && takes_one_factor(s.draws[at]->blend);
      laid[k] = one_factor;
    }
    // One whose layers all lie in groups that aren't laid is as well drawn.
    std::vector<char> hidden(s.draws.size());
    const auto hide = [&](const scene::DrawGroup& g) { std::fill(hidden.begin() + g.first, hidden.begin() + g.last, 1); };
    for (size_t k = 0; k < s.groups.size(); ++k)
      if (!laid[k] && (s.groups[k].isolated() || s.groups[k].clipped)) hide(s.groups[k]);
    for (size_t k = s.groups.size(); k-- > 0;) {
      if (!laid[k]) continue;
      const scene::DrawGroup& g = s.groups[k];
      bool any = false;
      for (size_t i = g.first + g.clipped; i < content_end(g) && !any; ++i) any = !hidden[i] && layer(i);
      if (!any) laid[k] = 0, hide(g);
    }
  }

  void find_draws() {
    const size_t n = s.draws.size();
    what.assign(n, Nothing), bar = 0;
    std::vector<int> set_apart(n + 1), clipped(n + 1);  // changes in how many such groups, that aren't laid, a draw is in
    std::vector<char> matte(n), held(n);
    uint32_t end = 0;  // of the group set apart that no other holds, seen last
    for (size_t k = 0; k < s.groups.size(); ++k) {
      const scene::DrawGroup& g = s.groups[k];
      if (laid[k]) {
        if (g.clipped) matte[g.first] = 1;
        for (size_t i = content_end(g); i < g.last; ++i) matte[i] = 1;
        for (size_t i = g.first; i < g.last; ++i) held[i] = 1;
        end = std::max(end, g.last);
        continue;
      }
      if (g.clipped) ++clipped.at(g.first), --clipped.at(g.last);
      if (!g.isolated()) continue;
      if (g.first >= end) {
        end = g.last;
        if (!takes_one_factor(g.blend)) bar = g.last;
      }
      ++set_apart.at(g.first), --set_apart.at(g.last);
    }
    int apart = 0, clips = 0;
    for (size_t i = 0; i < n; ++i) {
      apart += set_apart[i], clips += clipped[i];
      const scene::Draw2& d = *s.draws[i];
      const bool bars = !apart && !held[i] && !takes_one_factor(d.blend);
      if (matte[i]) {
        what[i] = Matte;
      } else if (apart || clips) {  // whatever it shows: it may be a clip
        what[i] = Other;
      } else {
        if (!(d.color[3] * d.opacity > 0) || !scene::composed_shows(d, s.header)) continue;
        const bool is = seen[i].view && d.blend == schema::BlendMode::Normal;
        if (is && !seen[i].view->shows()) continue;
        what[i] = is ? Layer : Other;
      }
      if (bars) bar = std::max(bar, i + 1);
    }
    for (size_t k = 0; k < s.groups.size(); ++k)  // a clip holds what blends and what comes after it alike
      if (const scene::DrawGroup& g = s.groups[k]; !laid[k] && g.clipped && g.first < bar) bar = std::max<size_t>(bar, g.last);
  }

  void find_runs() {
    runs.clear(), pieces.clear();
    std::vector<size_t> in;  // the groups that are laid about the draw, an outer one first
    size_t next = 0;
    bool open = false;
    if (bar) runs.push_back({0, bar}), pieces.push_back({LayerStack::Piece::Run, 0}), open = true;
    for (size_t i = bar;; ++i) {
      while (!in.empty() && s.groups[in.back()].last <= i) pieces.push_back({LayerStack::Piece::End, in.back()}), in.pop_back(), open = false;
      if (i >= s.draws.size()) break;
      for (; next < s.groups.size() && s.groups[next].first <= i; ++next)
        if (laid[next]) in.push_back(next), pieces.push_back({LayerStack::Piece::Start, next}), open = false;
      if (what[i] == Layer) open = false;
      if (what[i] != Other) continue;
      if (!open) pieces.push_back({LayerStack::Piece::Run, i}), runs.push_back({i, i}), open = true;
      runs.back().last = i + 1;
    }
  }

  size_t mattes(size_t group) const { return size_t(s.groups[group].clipped) + (s.groups[group].mask != schema::MaskKind::None); }
  // Those that begin before draw `end` are drawn. Whether any was laid.
  bool leave(size_t end) {
    bool any = false;
    for (size_t k = 0; k < s.groups.size() && s.groups[k].first < end; ++k) any = any || laid[k], laid[k] = 0;
    return any;
  }

  void find() {
    find_groups();
    for (;;) {
      do find_draws();
      while (leave(bar));
      find_runs();
      size_t all = runs.size();  // with those that let groups through
      for (size_t k = 0; k < s.groups.size(); ++k) all += laid[k] ? mattes(k) : 0;
      if (all <= kMostRuns) return;
      // From the front, up to the piece that takes the last: what lies below is one run with it, and in no group.
      size_t taken = 0, deep = 0, outer = 0, run = runs.size();
      for (auto p = pieces.rbegin(); taken < kMostRuns; ++p) {
        if (p->kind == LayerStack::Piece::Run) --run, ++taken;
        else if (p->kind == LayerStack::Piece::Start) --deep;
        else if (taken += mattes(p->at); deep++ == 0) outer = p->at;
      }
      if (leave(deep ? s.groups[outer].last : runs[run].last)) continue;
      bar = runs[run].last, find_runs();
      return;
    }
  }
};

}  // namespace

void cut_step(const std::shared_ptr<const scene::OverlayStep>& step, std::vector<Seen>& seen, bool cut, FrameLayers::Step& out,
              scene::FrameDescription& drawn, std::vector<StepLayers>& read) {
  const scene::OverlayStep& s = *step;
  const size_t n = s.draws.size();
  Cut c{s, seen, {}, {}, 0, {}, {}};
  if (cut) c.find();
  if (!cut || std::find(c.what.begin() + std::ptrdiff_t(c.bar), c.what.end(), Layer) == c.what.end()) {
    drawn.overlay.push_back(step);
    StepLayers& by = read.emplace_back();
    for (size_t i = 0; i < n; ++i)
      if (seen[i].view) read_by(by, *s.draws[i], seen[i]);
    return;
  }

  auto stack = std::make_shared<LayerStack>();
  // Draws [first, last) as a run of its own, with the groups among them. `all`: those too that show nothing or let a group through.
  std::vector<uint32_t> before(n + 1);  // of its run's draws
  const auto add_run = [&](size_t first, size_t last, bool all) {
    std::vector<const scene::Draw2*> draws;
    StepLayers& by = read.emplace_back();
    bool in_view = false;
    for (size_t i = first; i < last; ++i) {
      before[i] = uint32_t(draws.size());
      if (c.what[i] == Nothing && !all) continue;
      const scene::Draw2& d = *s.draws[i];
      draws.push_back(&d);
      in_view = in_view || d.place == scene::Place::InView;
      if (seen[i].view) read_by(by, d, seen[i]);
    }
    before[last] = uint32_t(draws.size());
    std::vector<scene::DrawGroup> groups;
    for (size_t k = 0; k < s.groups.size(); ++k) {
      scene::DrawGroup g = s.groups[k];
      if (c.laid[k] || g.first < first || g.first >= last) continue;
      // One that holds draws of another run too sets nothing apart, and would change nothing.
      if (g.last > last) continue;
      const uint32_t from = before[g.first], to = before[g.last];
      if (from == to) continue;
      g.mask_first = g.mask == schema::MaskKind::None ? 0 : before[g.mask_first], g.first = from, g.last = to;
      groups.push_back(g);
    }
    auto run = scene::make_overlay_step(std::move(draws), {step}, in_view ? s.header : std::nullopt);
    if (!groups.empty()) run = scene::with_groups(std::move(run), std::move(groups));
    if (s.base && c.bar && first == 0) run = scene::with_base(std::move(run), *s.base);
    drawn.overlay.push_back(std::move(run));
    return uint32_t(drawn.overlay.size() - out.first - 1);
  };
  // A clip's shape alone, all there.
  const auto add_clip = [&](const scene::Draw2& clip) {
    auto shape = std::make_shared<std::vector<scene::Draw2>>(1, clip);
    scene::Draw2& d = shape->front();
    d.paint = scene::PaintKind::Solid, d.color = {0, 0, 0, 1}, d.opacity = 1, d.brightness = 1, d.blend = schema::BlendMode::Normal;
    d.gradient = nullptr, d.picture = nullptr, d.field = nullptr, d.form = nullptr, d.edge = nullptr, d.rest = nullptr;
    drawn.overlay.push_back(scene::make_overlay_step({&d}, {step, shape}, d.place == scene::Place::InView ? s.header : std::nullopt));
    read.emplace_back();
    return uint32_t(drawn.overlay.size() - out.first - 1);
  };

  size_t i = 0, run = 0;
  const auto lay_to = [&](size_t to) {
    for (; i < to; ++i) {
      if (c.what[i] != Layer || i < c.bar) continue;
      read_by(out.laid, *s.draws[i], seen[i]);
      stack->turned = stack->turned || seen[i].view->place[LAYER_TURNED] != 0;
      stack->paints.push_back(paint_layer(*s.draws[i], seen[i].view, stack->pictures));
    }
  };
  std::vector<uint32_t> starts;
  for (const Cut::Piece& p : c.pieces) {
    LayerStack::Piece piece{.kind = p.kind};
    if (p.kind == LayerStack::Piece::Run) {
      lay_to(p.at), piece.at = uint32_t(stack->paints.size());
      const Cut::Run& r = c.runs[run++];
      piece.run = add_run(r.first, r.last, false), i = r.last;
    } else if (const scene::DrawGroup& g = s.groups[p.at]; p.kind == LayerStack::Piece::Start) {
      lay_to(g.first), piece.at = uint32_t(stack->paints.size());
      starts.push_back(uint32_t(stack->pieces.size()));
    } else {
      lay_to(g.last), piece.at = uint32_t(stack->paints.size());
      piece.start = starts.back(), starts.pop_back();
      piece.fade = g.opacity, stack->groups = true;
      if (g.clipped) piece.clip = add_clip(*s.draws[g.first]);
      if (g.mask != schema::MaskKind::None) piece.mask = add_run(g.mask_first, g.last, true), piece.luminance = g.mask == schema::MaskKind::Luminance;
    }
    stack->pieces.push_back(piece);
  }
  lay_to(n);
  if (s.base && !c.bar) stack->base = base_colour(*s.base);

  const Paints all(stack->paints, {}, stack->base, nullptr, stack->pictures);
  const size_t rows = all.size() + (all.base ? 1 : 0);
  const PaintTable table = paint_table(all, rows * PAINT_WORDS);
  stack->words.reserve(rows * PAINT_WORDS + table.words.size());
  for (const Paint& p : all.draws) {
    const auto row = paint_row(p, all, table);
    stack->words.insert(stack->words.end(), row.begin(), row.end());
  }
  if (all.base) stack->words.insert(stack->words.end(), all.base->begin(), all.base->end()), stack->words.resize(rows * PAINT_WORDS);
  stack->words.insert(stack->words.end(), table.words.begin(), table.words.end());
  while (stack->words.size() % 4) stack->words.push_back(0);
  for (const LayerStack::Piece& p : stack->pieces) {
    const bool end = p.kind == LayerStack::Piece::End;
    stack->words.insert(stack->words.end(), {p.at, uint32_t(p.kind) | uint32_t(p.luminance) << 2 | p.start << 8, end ? (p.clip ? *p.clip + 1 : 0) | (p.mask ? *p.mask + 1 : 0) << 16 : p.run, std::bit_cast<uint32_t>(p.fade)});
  }
  out.stack = std::move(stack);
}

// As the kernel does (coverage2d_stack.slang): in binary32, up to where nothing below shows.
Overlay lay(const LayerStack& stack, std::span<const Overlay* const> runs, int width, int height) {
  size_t reads = 0;
  for (const LayerStack::Piece& p : stack.pieces) reads += p.kind == LayerStack::Piece::Run ? 1 : size_t(p.clip.has_value()) + p.mask.has_value();
  if (runs.size() != reads) throw std::invalid_argument("coverage2d: another step's runs");
  const size_t W = size_t(width);
  Overlay out;
  out.pixels.resize(W * size_t(height)), out.entity.resize(W * size_t(height));  // no one asks for the ids of a kept layer
  struct Level {
    std::array<float, 3> color{};
    float left = 1, open = 1;                 // of what is below all so far; of the layers alone
    std::array<float, 4> points{1, 1, 1, 1};  // what the runs let through there
    float seen = 1;                           // of a group: what of it is let through, and there
    std::array<float, 4> let{1, 1, 1, 1};
  };
  for (size_t y = 0; y < size_t(height); ++y)
    for (size_t x = 0; x < W; ++x) {
      const auto shown = [&](uint32_t run) {
        const Y5& pixel = runs[run]->pixels[y * W + x];
        std::array<float, 8> v;
        for (size_t k = 0; k < 8; ++k) v[k] = from_half(uint16_t(pixel[k / 2] >> (16 * (k % 2))));
        return v;
      };
      const auto close = [](Level& l) {
        if (l.left == 0 && l.points == std::array<float, 4>{}) l.open = 0;
      };
      std::array<Level, kMostLaid + 1> levels;
      size_t deep = 0;
      size_t next = stack.pieces.size();
      for (size_t j = stack.paints.size();; --j) {
        for (; next && stack.pieces[next - 1].at == j; --next) {
          const LayerStack::Piece& p = stack.pieces[next - 1];
          if (p.kind == LayerStack::Piece::Run) {
            Level& l = levels[deep];
            if (!(l.open > 0)) continue;
            const auto v = shown(p.run);
            for (size_t k = 0; k < 3; ++k) l.color[k] += l.left * v[k];
            l.left *= 1.f - v[3];
            for (size_t k = 0; k < 4; ++k) l.points[k] *= 1.f - v[4 + k];
            close(l);
          } else if (p.kind == LayerStack::Piece::End) {
            Level& in = levels[++deep] = {};
            in.seen = p.fade, in.let.fill(p.fade);
            for (const auto& by : {p.clip, p.mask}) {
              if (!by) continue;
              const auto v = shown(*by);
              const bool light = p.luminance && by == p.mask;
              const float lit = v[0] * kLight[0] + v[1] * kLight[1] + v[2] * kLight[2];
              in.seen *= light ? lit : v[3];
              for (size_t k = 0; k < 4; ++k) in.let[k] *= light ? lit : v[4 + k];
            }
          } else {
            const Level& in = levels[deep--];
            Level& l = levels[deep];
            for (size_t k = 0; k < 3; ++k) l.color[k] += l.left * (std::min(in.color[k], 1.f) * in.seen);
            l.left *= 1.f - (1.f - in.left) * in.seen;
            for (size_t k = 0; k < 4; ++k) l.points[k] *= 1.f - (1.f - in.points[k] * in.open) * in.let[k];
            close(l);
          }
        }
        if (!j) break;
        Level& l = levels[deep];
        if (!(l.open > 0)) continue;
        const Paint& p = stack.paints[j - 1];
        const auto v = stack.pictures[p.gradient].layer->at(int(x), int(y));
        const float alpha = v[3] * p.color[3];
        for (size_t k = 0; k < 3; ++k) l.color[k] += l.left * (v[p.what & PICTURE_COLOUR ? k : 3] * p.color[k]);
        l.left *= 1.f - alpha, l.open *= 1.f - alpha;
      }
      Level& all = levels.front();
      if (stack.base && all.open > 0) {
        for (size_t k = 0; k < 3; ++k) all.color[k] += all.left * (float((*stack.base)[k]) * 0x1p-24f);
        all.left = all.open = 0;
      }
      for (float& c : all.color) c = std::clamp(c, 0.f, 1.f);
      for (float& p : all.points) p *= all.open;
      out.pixels[y * W + x] = pack_units({all.color[0], all.color[1], all.color[2], 1.f - all.left}, all.points);  // a run's own where nothing else shows
    }
  return out;
}

}  // namespace palladion::render::coverage2d
