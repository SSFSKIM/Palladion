// Private, serial CPU test. The real package and the opening snapshot are mandatory.
#include "w_math.h"
#include "paint_boundary.h"
#include "resource.h"

#include <chrono>
#include <optional>
#include <set>
#include <tuple>

namespace palladion::pq::resource {
namespace {
using namespace render::tier0;

auto counts(const StripStats& s) {
  return std::tie(s.segments, s.commands, s.mask_px, s.alpha_px, s.fill_px, s.complex_tiles,
                  s.gap_violations, s.self_mask_px, s.complex_tiles4);
}

void compare(const StripBuffer& stock, const StripBuffer& got, ThreadPool& pool, Overlay& expected) {
  ASSERT_TRUE(stock.same_content(got)) << "packed program, metadata, paints or dispatch";
  ASSERT_EQ(counts(stock.stats), counts(got.stats));
  if (!stock.paints.empty())
    ASSERT_EQ(0, std::memcmp(stock.paints.data(), got.paints.data(), stock.paints.size()*sizeof(Paint)));
  Overlay out;
  resolve(got, pool, out);
  ASSERT_EQ(expected.width, out.width);
  ASSERT_EQ(expected.height, out.height);
  ASSERT_EQ(expected.overflows, out.overflows);
  ASSERT_EQ(expected.entity.size(), out.entity.size());
  ASSERT_TRUE(expected.entity == out.entity);
  ASSERT_EQ(expected.rgba.size(), out.rgba.size());
  ASSERT_EQ(expected.alpha_at.size(), out.alpha_at.size());
  ASSERT_EQ(0, std::memcmp(expected.rgba.data(), out.rgba.data(), out.rgba.size()*sizeof(float)));
  ASSERT_EQ(0, std::memcmp(expected.alpha_at.data(), out.alpha_at.data(), out.alpha_at.size()*sizeof(float)));
}

using Clock = std::chrono::steady_clock;
static auto micros(Clock::time_point start) {
  return std::chrono::duration<double, std::micro>(Clock::now()-start).count();
}

struct ResourceFills : MathPackage {
  ThreadPool pool{1};
  StripBuilder stock{pool};
  OverlayLists fresh;
  StripBuffer reference;

  void load() {
    ASSERT_EQ(opened->package_hash().hex(), "170712cbeea9e918edbe23770e59c3816608947a789958f52c4c3fa18feac5ac");
    ASSERT_NO_FATAL_FAILURE(describe(0));
    ASSERT_NO_FATAL_FAILURE(oracle(0, fresh));
    ASSERT_EQ(fresh.paths.size(), 2337u);
    ASSERT_EQ(description->overlay.front()->draws.size(), 2287u);
    ASSERT_EQ(description->overlay.back()->draws.size(), 2337u);
  }

  void edit(Producer& producer, const std::vector<scene::Draw2>& draws, Overlay& image) {
    scene::DescriptionBuilder b;
    b.view(*description->view);
    b.overlay_step(draws);
    const auto f = b.finish();
    const auto bytes = scene::to_snapshot(*f);
    OverlayLists original;
    overlay_lists(*flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data()), width, height,
                  paths(independent), kFlattenTolerance, original);
    stock.build(original.steps.at(0), {}, reference);
    resolve(reference, pool, image);
    const auto& out = producer.build(*f, 0);
    ASSERT_NO_FATAL_FAILURE(compare(reference, out, pool, image));
  }
};

TEST_F(ResourceFills, EmptyPathAtPaintLimit) {
  boundary::Inputs inputs;
  const auto at=inputs.frame(kMaxPaints-1,true,71);
  const auto relabel=inputs.frame(kMaxPaints-1,true,0);
  const auto over=inputs.frame(kMaxPaints,false,0);
  const auto ref=inputs.stock(*at,pool);
  ASSERT_EQ(ref.paints.size(),kMaxPaints);
  ASSERT_FALSE(ref.commands.empty());
  ASSERT_EQ(ref.commands.front()>>16,kMaxPaints-1);
  ASSERT_THROW(inputs.stock(*over,pool),std::length_error);
  const auto sig=Producer::signature(*at,0);
  ASSERT_EQ(sig.order.size(),size_t(kMaxPaints)+1);
  ASSERT_EQ(sig,Producer::signature(*relabel,0));
  ASSERT_NE(sig,Producer::signature(*over,0));
  for (auto policy : {Policy::Program,Policy::Buckets,Policy::Rows}) {
    Producer p(pool,inputs.paths(),policy);
    const auto& first=p.build(*at,0);
    ASSERT_TRUE(first.same_content(ref));
    ASSERT_EQ(counts(first.stats),counts(ref.stats));
    const auto& hot=p.build(*relabel,0);
    ASSERT_TRUE(p.work.hit);
    ASSERT_EQ(hot.paints.size(),kMaxPaints);
    ASSERT_EQ(hot.paints.back().entity,0u);
    // Three unique keys suffice to reach the paint limit. A check only
    // in the missing-geometry batch would miss overflow by repetition.
    ASSERT_THROW(p.build(*over,0),std::length_error);
  }
}

TEST_F(ResourceFills, OccurrencesNotKeys) {
  ASSERT_NO_FATAL_FAILURE(load());
  // Pick an actual visible source rather than guessing a glyph or depending
  // on nonzero IDs in the benchmark. Label each raw occurrence separately.
  auto tagged = fresh.steps.front();
  for (size_t i=0; i<tagged.draws.size(); ++i) tagged.draws[i].entity = uint32_t(i+1);
  stock.build(tagged, {}, reference);
  Overlay image;
  resolve(reference, pool, image);
  auto at = std::find_if(image.entity.begin(), image.entity.end(), [](auto v){return v != 0;});
  ASSERT_NE(at, image.entity.end());
  const size_t pixel = size_t(at-image.entity.begin());
  auto ink = *description->overlay.front()->draws[*at-1];
  ink.color = {1,0,0,1};
  ink.opacity = 1;
  ink.entity = 17;
  auto front = ink;
  front.entity = 41;
  front.color = {0,1,0,1};
  front.opacity = .5f;
  for (auto policy : {Policy::Program, Policy::Buckets, Policy::Rows}) {
    Producer producer(pool, paths(opened), policy);
    ASSERT_NO_FATAL_FAILURE(edit(producer, {ink}, image));
    ASSERT_EQ(image.entity[pixel], 17u);
    ASSERT_FALSE(producer.work.hit);
    WordBank stale;
    stale.append(reference,false);
    ASSERT_NO_FATAL_FAILURE(edit(producer, {ink,front}, image));
    ASSERT_FALSE(producer.work.hit);
    ASSERT_EQ(image.entity[pixel], 41u);
    ASSERT_GT(reference.stats.complex_tiles4, 0u);
    stale.append(reference,true); // current palette, wrongly retained single-draw program
    ASSERT_FALSE(stale.matches(1,reference));
    if (policy!=Policy::Program) {
      ASSERT_EQ(producer.work.fetches, 0u);
      ASSERT_EQ(producer.work.flattened, 0u);
      ASSERT_GT(producer.work.sweeps, 0u);
    }
    auto label = front;
    label.entity = 0;
    ASSERT_NO_FATAL_FAILURE(edit(producer, {ink,label}, image));
    ASSERT_TRUE(producer.work.hit);
    ASSERT_EQ(image.entity[pixel], 0u);
    auto faint = front;
    faint.opacity = 0x1p-30f;
    ASSERT_NO_FATAL_FAILURE(edit(producer, {ink,faint}, image));
    ASSERT_TRUE(producer.work.hit);
    ASSERT_EQ(reference.paints.back().fixed[3], 0u);
    ASSERT_EQ(image.entity[pixel], 41u); // fixed zero is not an inactive paint
    auto off = front;
    off.opacity = 0;
    // Raw ordinal changes, effective geometry order does not. Also exchange
    // two identical keys and cross the opaque flag without reclassifying.
    ASSERT_NO_FATAL_FAILURE(edit(producer, {off,front,ink}, image));
    ASSERT_TRUE(producer.work.hit);
    ASSERT_EQ(producer.work.fetches, 0u);
    ASSERT_EQ(image.entity[pixel], 17u);
    ASSERT_NO_FATAL_FAILURE(edit(producer, {off,front}, image));
    ASSERT_FALSE(producer.work.hit);
    ASSERT_EQ(reference.stats.complex_tiles4, 0u);
    ASSERT_EQ(image.entity[pixel], 41u);
    auto moved = ink;
    moved.transform[5] += description->view->frame_size[0] * 2.f;
    ASSERT_NO_FATAL_FAILURE(edit(producer, {moved,front}, image));
    ASSERT_FALSE(producer.work.hit);
    if (policy!=Policy::Program) {
      ASSERT_EQ(producer.work.flattened, 1u);
      ASSERT_EQ(producer.work.reused_visits>0, policy==Policy::Rows);
      ASSERT_GT(producer.work.rebind_words, 0u);
    }
    auto other = front;
    other.fill_rule = front.fill_rule == schema::FillRule::NonZero
                          ? schema::FillRule::EvenOdd : schema::FillRule::NonZero;
    ASSERT_NO_FATAL_FAILURE(edit(producer, {moved,other}, image));
    ASSERT_FALSE(producer.work.hit);
    ASSERT_NO_FATAL_FAILURE(edit(producer, {}, image));
    ASSERT_TRUE(reference.paints.empty());
    ASSERT_EQ(image.entity[pixel], 0u);
  }
}

TEST_F(ResourceFills, FirstExposure) {
  ASSERT_NO_FATAL_FAILURE(load());
  Producer program(pool, paths(opened), Policy::Program);
  Producer buckets(pool, paths(opened), Policy::Buckets);
  Producer rows(pool, paths(opened), Policy::Rows);
  WordBank bank;
  StripBuffer opening_program;
  Overlay opening, later;
  std::vector<bool> changed(width/8 * (height/8));
  size_t fresh_draws=0, compiled=0, program_hits=0;
  std::cout << "step policy raw live hit lookups fetches resource_B bridge_B flattened segments "
               "sweeps reused_visits processed_rows rebind_words palette_B program_B cache_B row_B "
               "fresh_segments fresh_build_us candidate_us\n";
  for (unsigned k=0; k<steps; ++k) {
    SCOPED_TRACE(k);
    const auto start = Clock::now();
    stock.build(fresh.steps[k], {}, reference);
    const auto fresh_us = micros(start);
    auto& expected = k ? later : opening;
    resolve(reference, pool, expected);
    if (k) for (size_t p=0; p<width*height; ++p)
      if (std::memcmp(&opening.rgba[4*p], &later.rgba[4*p], 4*sizeof(float)) ||
          std::memcmp(&opening.alpha_at[4*p], &later.alpha_at[4*p], 4*sizeof(float)))
        changed[(p/width/8)*(width/8)+(p%width)/8] = true;
    for (auto* producer : {&program, &buckets, &rows}) {
      const auto t = Clock::now();
      const auto& out = producer->build(*description, k);
      const auto us = micros(t);
      ASSERT_NO_FATAL_FAILURE(compare(reference, out, pool, expected));
      const auto& w = producer->work;
      if (producer==&program) {
        if (!k) opening_program=reference;
        const auto before=bank.words.size();
        bank.append(out,w.hit);
        ASSERT_TRUE(bank.matches(k,reference));
        ASSERT_EQ(bank.words.size()==before,w.hit);
      }
      if (w.hit) {
        ASSERT_EQ(w.fetches, 0u);
        ASSERT_EQ(w.flattened, 0u);
        ASSERT_EQ(w.sweeps, 0u);
      }
      const char* name = producer==&program ? "program" : producer==&buckets ? "buckets" : "rows";
      std::cout << k << ' ' << name << ' '
                << description->overlay[k]->draws.size() << ' ' << out.paints.size() << ' '
                << w.hit << ' ' << w.lookups << ' ' << w.fetches << ' ' << w.resource_bytes << ' '
                << w.bridge_bytes << ' ' << w.flattened << ' ' << w.segments << ' ';
      if (producer==&program && !w.hit) std::cout << "- - - - ";
      else std::cout << w.sweeps << ' ' << w.reused_visits << ' ' << w.processed_rows << ' '
                     << w.rebind_words << ' ';
      std::cout << out.paints.size()*sizeof(Paint) << ' ' << program_bytes(out) << ' '
                << producer->cache_bytes() << ' ' << producer->row_bytes() << ' ' << reference.stats.segments << ' '
                << fresh_us << ' ' << us << '\n';
    }
    fresh_draws += reference.paints.size();
    compiled += rows.work.flattened;
    ASSERT_EQ(program.work.hit, rows.work.hit);
    ASSERT_EQ(buckets.work.hit, rows.work.hit);
    ASSERT_EQ(buckets.work.flattened, rows.work.flattened);
    ASSERT_EQ(buckets.work.sweeps, rows.work.sweeps + rows.work.reused_visits);
    program_hits += program.work.hit;
  }
  ASSERT_EQ(std::count(changed.begin(), changed.end(), true), 1157);
  ASSERT_TRUE(bank.matches(0,opening_program)) << "later palette overwrote opening";
  ASSERT_LT(bank.words.size(), bank.dense_words);
  std::cout << "dense_words_B=" << 4*bank.dense_words << " shared_words_B=" << 4*bank.words.size()
            << " paints_B=" << sizeof(Paint)*bank.paints.size() << '\n';
  ASSERT_LT(compiled, fresh_draws);
  ASSERT_GT(program_hits, 0u) << "no paint-only transitions on the package";
}

// Optional incidence check, NOT a timing or rendering run. All sections
// assumed demanded in sequence. Do not fetch resources to test admission.
TEST_F(ResourceFills, DISABLED_OrderedWindow) {
  ASSERT_EQ(opened->package_hash().hex(), "170712cbeea9e918edbe23770e59c3816608947a789958f52c4c3fa18feac5ac");
  struct Slot {
    std::optional<Signature> held;
    size_t builds=0, draws=0;
    void visit(const Signature& s, bool bypass_shorter=false) {
      if (held && *held==s) return;
      ++builds;
      draws+=s.order.size();
      if (!bypass_shorter || !held || s.order.size()>=held->order.size()) held=s;
    }
  };
  Slot local, last, longest;
  size_t visits=0, total=0, short_lists=0, unique_per_frame=0;
  for (int frame=0; frame<600; ++frame) {
    SCOPED_TRACE(frame);
    ASSERT_NO_FATAL_FAILURE(describe(frame));
    local.held.reset();
    std::set<Signature::Key> unique;
    for (unsigned k=0; k<steps; ++k) {
      SCOPED_TRACE(k);
      const auto s=Producer::signature(*description,k);
      ++visits;
      total+=s.order.size();
      local.visit(s);
      last.visit(s);
      longest.visit(s,true);
      unique.insert(s.order.begin(),s.order.end());
      if (s.order.size()!=2337) {
        ++short_lists;
        std::cout << "short frame=" << frame << " step=" << k << " effective=" << s.order.size() << '\n';
      }
    }
    unique_per_frame+=unique.size();
  }
  std::cout << "demand=" << visits << " occurrences=" << total << " short=" << short_lists
            << " local=" << local.builds << '/' << local.draws << " local_unique=" << unique_per_frame
            << " last=" << last.builds << '/' << last.draws
            << " longest=" << longest.builds << '/' << longest.draws << '\n';
  EXPECT_EQ(visits,4800u);
  EXPECT_EQ(total,11217100u);
  EXPECT_EQ(short_lists,10u);
  EXPECT_EQ(local.builds,610u);
  EXPECT_EQ(local.draws,1425070u);
  EXPECT_EQ(unique_per_frame,1402200u);
  EXPECT_EQ(last.builds,20u);
  EXPECT_EQ(last.draws,46240u);
  EXPECT_EQ(longest.builds,11u);
  EXPECT_EQ(longest.draws,25207u);
}
}  // namespace
}  // namespace palladion::pq::resource

int main(int argc, char** argv) {
  if (!std::getenv("PLD_W_MATH")) {
    std::cerr << "PLD_W_MATH must point to the pinned N1 package\n";
    return 2;
  }
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
