// The node's streams of one step against a plain walk of the step: every
// tile in its list, once; flat values against the finished pixels; work
// counted pixel by pixel on the expanded records.
#pragma once
#include "palladion/render/coverage2d/image.h"
#include <array>
#include <bit>
#include <cstring>
#include <stdexcept>

#include "palladion/render/coverage2d/streams.h"
#include "palladion/render/tier0/fixed.h"

namespace palladion::render::coverage2d::testing {

inline void hold(bool ok, const char* what) {
  if (!ok) throw std::runtime_error(what);
}

struct PlainWork {
  TileWork edged, complex;
  bool any_edged = false, any_complex = false;
};

inline PlainWork plain_work(Record record) {
  PlainWork out;
  const auto r = canonical(record);
  const uint32_t n = r[0];
  const uint32_t* bits = r[1] & kHasComplex ? r.data() + 2 : nullptr;
  const uint32_t* entry = r.data() + (bits ? 10 : 2);
  const uint32_t* read = entry + n;
  uint32_t simple[256] = {}, masks[256] = {}, complex = 0;
  const auto cx = [&](int q) { return bits && ((bits[q / 32] >> (q % 32)) & 1); };
  for (int q = 0; q < 256; ++q) complex += cx(q);
  for (uint32_t e = 0; e < n; ++e) {
    if (!(entry[e] >> 31) || entry[e] >= kBorder) continue;
    out.any_edged = true;
    const uint32_t* rows = read;
    read += 16;
    for (int q = 0; q < 256; ++q)
      if ((rows[q / 16] >> (16 + q % 16)) & 1) cx(q) ? (masks[q] += 2, read += 2) : (++simple[q], ++read);
  }
  out.any_complex = complex != 0;
  out.edged.entries = out.complex.entries = n;
  for (int q = 0; q < 256; ++q) {
    out.edged.payload += simple[q], out.edged.pixel_payload = std::max(out.edged.pixel_payload, simple[q]);
    out.complex.payload += masks[q], out.complex.pixel_payload = std::max(out.complex.pixel_payload, masks[q]);
  }
  out.complex.batches = (complex + 31) / 32;
  out.complex.batch_entries = uint64_t(out.complex.batches) * n;
  return out;
}

struct Seen {
  size_t empty = 0, flat = 0, values = 0, edged = 0, complex = 0, levels = 0, creased = 0;
};

inline Seen check_streams(const CpuStep& step) {
  const auto lists = tile_lists(step);
  const auto n = stream_bytes(lists, step);
  // One spare word each, which must stay as it was.
  std::vector<uint32_t> tiles(n.tiles / 4 + 1, 0xdeadbeef), words(n.words / 4 + 1, 0xdeadbeef), paints(n.paints / 4 + 1, 0xdeadbeef);
  write_streams(lists, step, std::as_writable_bytes(std::span(tiles)), std::as_writable_bytes(std::span(words)),
                std::as_writable_bytes(std::span(paints)));
  hold(tiles.back() == 0xdeadbeef && words.back() == 0xdeadbeef && paints.back() == 0xdeadbeef, "written past the end");
  const auto v = step.view();
  hold(std::ranges::equal(std::span(words).first(words.size() - 1), v.words), "words differ");
  const auto draws = step.paints();
  for (size_t i = 0; i < draws.size(); ++i) {
    std::array<uint32_t, PAINT_WORDS> row;
    std::copy_n(paints.data() + PAINT_WORDS * i, PAINT_WORDS, row.data());
    const uint32_t* p = row.data();
    if (draws[i].edge) {  // whose record has what else stood in the row
      const auto& edge = draws.edges[draws[i].edge - 1];
      hold(p[PAINT_MORE] % 4 == 0 && (p[PAINT_WHAT] & PAINT_EDGE) != 0, "an edge's row differs");
      const auto words = std::span(paints).subspan(p[PAINT_MORE], edge.words.size());
      for (size_t k = 0; k < words.size(); ++k) hold(words[k] == edge.words[k] || k == EDGE_MORE || (k == EDGE_COLOURS && edge.list), "an edge's record differs");
      if (edge.list) hold(std::ranges::equal(std::span(paints).subspan(words[EDGE_COLOURS], edge.list->words.size()), edge.list->words), "an edge's list differs");
      row[PAINT_MORE] = words[EDGE_MORE];
    }
    hold(p[PAINT_ENTITY] == draws[i].entity && p[PAINT_WHAT] == draws[i].what, "a paint differs");
    const bool tinted = std::ranges::equal(std::span(p, 4), draws[i].color, {}, {}, [](float f) { return std::bit_cast<uint32_t>(f); });
    const auto bent = [&](uint32_t at) {
      const auto& net = draws.nets[draws[i].net - 1].words;
      hold(std::ranges::equal(std::span(paints).subspan(at, net.size()), net), "a net differs");
    };
    if (draws[i].kind() == PAINT_FIELD) {
      const auto& first = draws.pictures[draws[i].gradient];
      const uint32_t* place = paints.data() + lists.places + PICTURE_WORDS * draws[i].gradient;
      hold(p[PAINT_MORE] == draws[i].gradient * (PICTURE_WORDS / 4) && p[3] == std::bit_cast<uint32_t>(draws[i].color[3]), "a field's row differs");
      hold(std::ranges::equal(std::span(paints).subspan(p[PAINT_AT], first.list->words.size()), first.list->words), "a field's list differs");
      for (size_t k = 0; k < PICTURE_WORDS; ++k) hold(place[k] == first.place[k] || (k == FIELD_NET && draws[i].net), "a field's place differs");
      if (draws[i].net) bent(place[FIELD_NET]);
      continue;
    }
    if (draws[i].kind() == PAINT_FORM) {
      const auto& form = draws.forms[draws[i].gradient];
      const auto words = std::span(paints).subspan(p[PAINT_AT], form.words.size());
      hold(p[PAINT_AT] % 4 == 0 && p[3] == std::bit_cast<uint32_t>(draws[i].color[3]), "a form's row differs");
      const uint32_t lights = form.words[FORM_LIGHTS];
      const auto row = [&](uint32_t k) { return form.under && k >= FORM_ROW && k < FORM_ROW + PAINT_WORDS; };
      if (form.under) hold(words[FORM_ROW + PAINT_WHAT] == form.under->what && words[FORM_ROW + PAINT_ENTITY] == form.under->entity, "what lies under a form differs");
      if (form.wide) {
        hold(!EVEN_PAINT(p[PAINT_WHAT]), "a varying wide field was treated as constant");
        if (draws[i].opaque() && !draws[i].net && !words[FORM_STROKES] &&
            form.under && form.under->plain())
          hold(DIRECT_FORM(p[PAINT_WHAT]) == FORM_SIMPLE, "a solid wide receiver missed the lit kernel");
      }
      if (form.wide)
        hold(std::ranges::any_of(lists.paints.wide, [&](const auto& job) {
          return job.field == form.wide && words[FORM_WIDE] == 1 + job.output;
        }), "a form's light field differs");
      for (uint32_t k = 0; k < words.size(); ++k)
        hold(words[k] == form.words[k] || (k == FORM_WIDE && form.wide) || (k == FORM_NET && draws[i].net) || row(k) || (k >= lights && (k - lights) % LIGHT_WORDS == LIGHT_LIST), "a form's record differs");
      for (size_t k = 0; k < form.lists.size(); ++k) {
        const auto& list = form.lists[k]->words;
        hold(std::ranges::equal(std::span(paints).subspan(words[lights + k * LIGHT_WORDS + LIGHT_LIST], list.size()), list), "a form's list differs");
      }
      if (draws[i].net) bent(words[FORM_NET]);
      continue;
    }
    if (draws[i].kind() == PAINT_IMAGE || draws[i].kind() == PAINT_PICTURE) {
      const auto& picture = draws.pictures[draws[i].gradient];
      hold(p[PAINT_AT] == draws[i].gradient * (PICTURE_WORDS / 4) && tinted, "a picture's row differs");
      const uint32_t* places = paints.data() + lists.places;
      hold(std::equal(picture.place.begin(), picture.place.end(), places + PICTURE_WORDS * draws[i].gradient), "a picture's place differs");
      if (draws[i].net) bent(p[PAINT_MORE]);
      // Its addresses, as bytes from the first word behind the places.
      const uint32_t* own = places + PICTURE_WORDS * draws.pictures.size();
      const auto at = lists.paints.addresses(draws[i].gradient, 1 << 20, {});
      for (size_t k = 0; const auto& of : picture.sources()) {
        const uint64_t to = at[k++];
        if (!of) {
          hold(to == 0, "the address of a picture that is not there");
          continue;
        }
        hold(to % 16 == 0 && to >= 1 << 20 && std::ranges::equal(std::span(own + (to - (1 << 20)) / 4, of->words), *of->make()), "a picture's words differ");
      }
      continue;
    }
    if (draws[i].kind() == PAINT_SOFT && draws[i].net) bent(p[PAINT_MORE]);
    if (draws[i].kind() != PAINT_SOLID && draws[i].kind() != PAINT_SOFT) {
      const auto& g = draws.gradients[draws[i].gradient];
      hold(std::ranges::equal(std::span(p, 3), g.form, {}, {}, [](float f) { return std::bit_cast<uint32_t>(f); }), "a gradient's form differs");
      if (!g.stops.empty()) {
        const auto place = std::span(paints).subspan(p[PAINT_MORE], PLACE_FIRST + g.stops.size());
        hold(place[PLACE_REACH] == std::bit_cast<uint32_t>(g.reach) && place[PLACE_GRAIN] == g.grain * (PICTURE_WORDS / 4) &&
                 place[PLACE_STRENGTH] == std::bit_cast<uint32_t>(g.strength) && place[PLACE_STOPS] == g.stops.size() &&
                 std::ranges::equal(place.subspan(PLACE_FIRST), g.stops, {}, {}, [](float f) { return std::bit_cast<uint32_t>(f); }),
             "a gradient's grain differs");
        if (draws[i].net) bent(place[PLACE_NET]);
      } else if (draws[i].net) {
        const auto place = std::span(paints).subspan(p[PAINT_MORE], PLACE_WORDS + 4);
        hold(place[PLACE_REACH] == std::bit_cast<uint32_t>(g.reach), "a bent gradient's reach differs");
        bent(place[PLACE_NET]);
      } else if (draws[i].kind() == PAINT_LINEAR) hold(p[PAINT_MORE] == std::bit_cast<uint32_t>(g.reach), "a gradient's reach differs");
      else hold(std::ranges::equal(std::span(paints).subspan(p[PAINT_MORE], PLACE_WORDS), g.place), "a gradient's place differs");
      hold(std::ranges::equal(std::span(paints).subspan(p[PAINT_AT], g.list->words.size()), g.list->words),
           "a gradient's list differs");
      hold(p[3] == std::bit_cast<uint32_t>(draws[i].color[3]), "a gradient's opacity differs");
      continue;
    }
    for (size_t k = 0; k < 4; ++k) hold(p[k] == uint32_t(tier0::to_fixed(draws[i].color[k])), "a paint's colour differs");
    hold(std::bit_cast<float>(p[PAINT_KEEP]) == 1.f - draws[i].color[3], "a paint differs");
    hold((p[3] == 1u << 24) == (draws[i].color[3] == 1), "a paint's opacity differs");
  }
  hold((lists.base != 0) == draws.base.has_value() && lists.plain == (draws.plain() && !draws.groups), "the step's kind differs");
  if (draws.base) hold(std::ranges::equal(std::span(paints).subspan(PAINT_WORDS * (lists.base - 1), 4), *draws.base), "the base differs");

  const Overlay pixels = step.finish();
  const auto every = [&](uint32_t tile, const Y5& y5, uint32_t entity) {
    const int x0 = int(tile % lists.tiles_x) * kTile, y0 = int(tile / lists.tiles_x) * kTile;
    for (int y = y0; y < std::min(y0 + kTile, v.height); ++y)
      for (int x = x0; x < std::min(x0 + kTile, v.width); ++x) {
        const size_t at = size_t(y) * size_t(v.width) + size_t(x);
        if (pixels.pixels[at] != y5 || pixels.entity[at] != entity) return false;
      }
    return true;
  };
  hold(lists.width == uint32_t(v.width) && lists.height == uint32_t(v.height) && lists.tiles_x == uint32_t(v.width + 15) / 16,
       "a list's extent differs");
  std::vector<uint8_t> listed(v.index.size());
  uint32_t end = 0;
  const auto part = [&](const TileList& list, uint32_t each) {
    hold(list.first == end, "the lists leave a gap");
    end += list.count * each;
    return std::span<const uint32_t>(tiles).subspan(list.first, size_t(list.count) * each);
  };
  const auto take = [&](std::span<const uint32_t> list, size_t i, size_t each) {
    const uint32_t tile = list[i * each];
    hold(tile < listed.size() && !listed[tile] && (i == 0 || list[(i - 1) * each] < tile), "a tile listed twice, or out of order");
    listed[tile] = 1;
    return tile;
  };
  const auto empty = part(lists.empty, 1), flat = part(lists.flat, 2), values = part(lists.values, 5), stored = part(lists.stored, 2);
  const std::array edged{part(lists.edged, 2), part(lists.few, 2), part(lists.many, 2), part(lists.drawn, 2), part(lists.lit, 2), part(lists.brush, 2), part(lists.creased, 2)};
  const std::array complex{part(lists.complex, 2), part(lists.few_complex, 2), part(lists.many_complex, 2), part(lists.drawn_complex, 2), part(lists.creased_complex, 2)};
  hold(size_t(end) + 1 == tiles.size(), "the lists do not fill the stream");
  {
    std::vector<uint32_t> want((v.index.size() + 31) / 32 * 2);
    for (const auto& list : edged)
      for (size_t i = 0; i < list.size(); i += 2) want[list[i] / 32 * 2] |= 1u << (list[i] % 32);
    uint32_t before = 0;
    for (size_t k = 0; k < want.size(); k += 2) {
      want[k + 1] = before;
      for (uint32_t bits = want[k]; bits; bits &= bits - 1) ++before;
    }
    hold(std::ranges::equal(stored, want) && before == lists.stored_tiles(), "the stored tiles' bits differ");
  }
  for (size_t i = 0; i < lists.empty.count; ++i) {
    const uint32_t t = take(empty, i, 1);
    hold(v.tile(t).empty() && every(t, lists.nothing.y5, 0), "a tile with a record listed as empty");
  }
  for (size_t i = 0; i < lists.flat.count; ++i) {
    const uint32_t t = take(flat, i, 2), at = flat[i * 2 + 1];
    hold(at < lists.values.count, "a flat value out of range");
    FlatValue value;
    std::memcpy(&value, values.data() + at * 5, sizeof value);
    hold(!v.tile(t).empty() && !plain_work(v.tile(t)).any_edged && every(t, value.y5, value.entity), "a flat tile's value differs");
  }
  ListWork simple, mask;
  const auto add = [](ListWork& sum, const TileWork& t) {
    sum.entries += t.entries, sum.payload += t.payload, sum.batches += t.batches, sum.batch_entries += t.batch_entries;
    const auto most = [](auto& a, auto b) { a = std::max(a, b); };
    most(sum.worst.entries, t.entries), most(sum.worst.payload, t.payload), most(sum.worst.pixel_payload, t.pixel_payload);
    most(sum.worst.batches, t.batches), most(sum.worst.batch_entries, t.batch_entries);
  };
  Seen seen{lists.empty.count, lists.flat.count, lists.values.count, lists.edged.count, lists.complex.count,
            size_t(lists.few.count) + lists.many.count + lists.drawn.count + lists.lit.count + lists.brush.count + lists.creased.count};
  uint64_t level_entries = 0;
  for (size_t kind = 0; kind < edged.size(); ++kind) {
  size_t c = 0;
  for (size_t i = 0; i < edged[kind].size() / 2; ++i) {
    const uint32_t t = take(edged[kind], i, 2);
    const uint32_t levels = step.counts()[t].levels;
    const auto r = v.tile(t);
    const auto some = [&](auto&& is) {
      return std::ranges::any_of(r.subspan(r[1] & kHasComplex ? 10 : 2, r[0]), [&](uint32_t e) { return e < kBorder && is(draws[e & kIndexMask].what); });
    };
    const auto lean = [&](const Paint& p) {
      return PAINT_LEAN(p.what) || ((p.kind() == PAINT_LINEAR || p.kind() == PAINT_RADIAL) && even_gradient(p.what, draws.gradients[p.gradient], t % lists.tiles_x, t / lists.tiles_x));
    };
    const bool grows = some([](uint32_t what) { return PAINT_GROWS(what); }), rare = grows || some([](uint32_t what) { return (what & PAINT_RARE) != 0; }), other = std::ranges::any_of(r.subspan(r[1] & kHasComplex ? 10 : 2, r[0]), [&](uint32_t e) { return e < kBorder && !lean(draws[e & kIndexMask]); }), drawn = (grows && other) || some([](uint32_t what) { return PAINT_DRAWN(what) && !PAINT_GROWS(what); }) ||
        std::ranges::any_of(r.subspan(r[1] & kHasComplex ? 10 : 2, r[0]), [&](uint32_t e) { return e >= (kBorder | 2u << kBorderShift) && BLEND_FURTHER(draws.groups->ends[e & kEndMask].blend); });
    const auto lit = r[0] == 1 && !(r[1] & kHasComplex) && r[2] < kEdged ? DIRECT_FORM(draws[r[2] & kIndexMask].what) : 0;
    bool creased = false;  // a pixel of the tile lies in a cell whose pixels may show more than one place
    for (const uint32_t e : r.subspan(r[1] & kHasComplex ? 10 : 2, r[0]))
      if (const uint32_t net = e < kBorder ? draws[e & kIndexMask].net : 0; net && !draws.nets[net - 1].leans) {
        const auto& n = draws.nets[net - 1].words;
        const auto cell = [&](uint32_t p, uint32_t corner, uint32_t many) { return uint32_t(std::clamp((int32_t(p) - int32_t(corner)) >> n[NET_SHIFT], 0, int32_t(many) - 1)); };
        for (uint32_t q = 0; q < 256; ++q)
          creased |= (n[NET_HEADER + 2 * (cell(t / lists.tiles_x * 16 + q / 16, n[NET_CORNER + 1], n[NET_ROWS]) * n[NET_COLUMNS] + cell(t % lists.tiles_x * 16 + q % 16, n[NET_CORNER], n[NET_COLUMNS])) + 1] & (SHEET_READ(draws[e & kIndexMask].what) ? NET_LAPS : NET_LAPS | NET_SQUEEZES)) != 0;
      }
    if (creased || kind == 6) {
      hold(kind == 6, "a tile with a crease in another list");
      seen.creased += creased;
    } else hold(kind == (lit == FORM_SIMPLE ? 4 : lit == FORM_BRUSH ? 5 : drawn || draws.above ? 3 : other ? 2 : rare || levels > 1 ? 1 : 0), "a tile in the list of other levels");
    const auto w = plain_work(v.tile(t));
    const auto entries = v.tile(t).subspan(2, w.any_edged ? 0 : v.tile(t)[0]);
    const bool graded = std::ranges::any_of(entries, [&](uint32_t e) { return e < kBorder && !EVEN_PAINT(draws[e & kIndexMask].what); });
    hold((w.any_edged || graded) && edged[kind][i * 2 + 1] == v.index[t].offset, "an edged tile's record differs");
    hold(edged_work(step, t) == w.edged && complex_work(step, t) == w.complex, "a tile's work differs");
    add(simple, w.edged);
    if (kind) level_entries += std::max(levels, 2u) * (w.edged.entries + w.complex.batch_entries);
    if (!w.any_complex) continue;
    hold(kind != 4 && kind != 5, "a whole form with complex pixels");
    const auto& own = complex[kind == 6 ? 4 : kind];
    hold(c * 2 < own.size() && own[c * 2] == t && own[c * 2 + 1] == v.index[t].offset, "a complex tile is missing");
    add(mask, w.complex);
    ++c;
  }
  hold(kind == 4 || kind == 5 || c * 2 == complex[kind == 6 ? 4 : kind].size(), "a tile listed as complex without a complex pixel");
  }
  hold(level_entries == lists.level_entries, "the work of tiles with levels differs");
  hold(std::ranges::all_of(listed, [](uint8_t x) { return x != 0; }), "a tile in no list");
  hold(simple == lists.edged_work && mask == lists.complex_work, "a list's work differs");
  if (draws.groups)
    for (size_t k = 0; k < draws.groups->ends.size(); ++k) {
      const LevelEnd& e = draws.groups->ends[k];
      const auto w = std::span(paints).subspan(lists.ends + k * kEndWords, kEndWords);
      hold(w[0] == uint32_t(tier0::to_fixed(e.opacity)) && std::bit_cast<float>(w[1]) == e.opacity && w[2] == (e.blend | uint32_t(e.mask) << 8),
           "a group's end differs");
    }
  hold(n.paints == (size_t(lists.ends) + (draws.groups ? draws.groups->ends.size() * kEndWords : 0) + lists.paints.picture_words()) * 4, "the paints' size differs");
  return seen;
}

}  // namespace palladion::render::coverage2d::testing
