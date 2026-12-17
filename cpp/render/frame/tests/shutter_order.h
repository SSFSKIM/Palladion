// Lifetime checks on the final CPU pass graph, after L4 ordering and slot
// remapping. Never bind, submit or publish these hand-constructed outcomes.
namespace shutter_order {
using namespace palladion;
using namespace graph;
using Id = std::uint32_t;

struct Counts {
  Id chunks = 0;
  Id screen = 0, scene = 0, carried_screen = 0, carried_scene = 0, pick = 0, folds = 0;
};

// A carried key must still denote the same piece, with the allocation
// its last physical writer left before the failing segment. Derive that
// boundary from the graph, not the allocator's own carry bookkeeping.
::testing::AssertionResult check_carry(const Instance& prior, Id cut, const SlotSite& slot, gpu::SlotDecl d) {
  const auto& u = prior.units.at(0);
  const auto& g = u.graph;
  const auto it = std::ranges::find(g.slots, d.key, &gpu::SlotDecl::key);
  if (it == g.slots.end()) return ::testing::AssertionFailure() << "unknown carried key";
  const Id id = Id(it - g.slots.begin());
  const auto& old = u.slots.at(id);
  d.carried = false;
  if (d.own != gpu::Ownership::FrameLocal || !d.kept || d != *it || old.role != SlotSite::Role::Product ||
      old.shadow || slot.shadow || old.node != slot.node || old.index != slot.index ||
      old.component != slot.component || old.part != slot.part || old.parts != slot.parts)
    return ::testing::AssertionFailure() << "changed carried piece " << d.key;

  const auto stop = g.lists.at(g.segments.at(cut).firstList).firstPass;
  for (Id p = Id(g.passes.size()); p-- > 0;) {
    const auto& pass = g.passes[p];
    for (Id j = 0; j < pass.useCount; ++j) {
      const auto& use = g.uses.at(pass.firstUse + j);
      if (use.slot != id || use.access == gpu::Access::Read) continue;
      const auto& site = u.passes.at(p);
      if (p >= stop || site.kind != PassSite::Kind::Work || prior.works.at(site.work).node != slot.node)
        return ::testing::AssertionFailure() << "invalid prior writer of " << d.key << " at " << p << " cutoff " << stop;
      return ::testing::AssertionSuccess();
    }
  }
  return ::testing::AssertionFailure() << "unwritten carried piece " << d.key;
}

::testing::AssertionResult verify(const Instance& in, const Plan& plan, bool screen_cycle, bool scene_cycle,
                                  Counts& counts, const Instance* prior = nullptr, Id cut = 0) {
  const auto& unit = in.units.at(0);
  const auto& g = unit.graph;
  const auto& picture = plan.nodes.at(plan.picture);
  std::vector<Id> owner(g.slots.size(), UINT32_MAX);
  std::array<Id, 8> rows{};
  constexpr uint64_t groups = 60 * 540;  // 64 x 4 tiles in a 3840 x 2160 frame
  std::map<Id, uint64_t> written;
  struct ViewWrites {
    uint64_t rows = 0;
    Id tails = 0, required = 0;
  };
  std::map<Id, ViewWrites> views;
  for (Id i = 0; i < g.slots.size(); ++i) {
    const auto& slot = unit.slots.at(i);
    const auto& d = g.slots[i];
    if (slot.role != SlotSite::Role::Product) {
      if (d.carried) return ::testing::AssertionFailure() << "carried non-product";
      continue;
    }
    const auto& product = plan.products.at(slot.index);
    if (product.root && !d.kept) return ::testing::AssertionFailure() << "unkept root";
    if (d.carried) {
      if (!prior || product.node != slot.node) return ::testing::AssertionFailure() << "unexpected carry";
      if (auto valid = check_carry(*prior, cut, slot, d); !valid) return valid;
      owner[i] = slot.node;
    }
    if (picture.ids && slot.index == *picture.ids) counts.pick += d.carried;
    const bool screen = product.form == render::regions::kOverlay;
    if (!screen && product.form != kY10) continue;
    if (screen && d.carried) written[slot.node] = groups;
    if (!screen && slot.component == 4) {
      // All fresh views share one edge demand, even when only one overflowed.
      // The kept prefix still occupies its original cold allocations.
      const auto records = 3840ull * 2160 / (prior && !d.carried ? 8 : 16);
      if (d.kind != gpu::SlotKind::Bytes || d.bytes != records * 64)
        return ::testing::AssertionFailure() << "Y10 store " << d.key << ": " << d.bytes << " vs " << records * 64;
    }
    ++(screen ? counts.screen : counts.scene);
    (screen ? counts.carried_screen : counts.carried_scene) += d.carried;
    if ((screen ? screen_cycle : scene_cycle) &&
        (d.kept || d.carried || product.root || d.own != gpu::Ownership::FrameLocal))
      return ::testing::AssertionFailure() << "non-private slot reused";
  }
  // The diagnostic name of a merged slot belongs to its first producer.
  // Look through actual writes instead. Each full-width composite band
  // must still see the logical producer of its own input at both ports.
  for (Id i = 0; i < unit.passes.size(); ++i) {
    const auto& site = unit.passes[i];
    if (site.kind != PassSite::Kind::Work) continue;
    const auto& work = in.works.at(site.work);
    const bool fold = work.node == plan.picture;
    const auto& pass = g.passes.at(i);
    Id mask = 0;
    for (Id j = 0; j < pass.useCount; ++j) {
      const auto& use = g.uses.at(pass.firstUse + j);
      const auto& slot = unit.slots.at(use.slot);
      if (slot.role != SlotSite::Role::Product) continue;
      const auto& product = plan.products.at(slot.index);
      const bool screen = product.form == render::regions::kOverlay;
      if (!screen && product.form != kY10) continue;
      auto& actual = owner[use.slot];
      if (fold) {
        const auto expected = picture.wiring.at(screen ? 1 : 0).at(site.tmpl).node;
        if (use.access != gpu::Access::Read || actual != expected)
          return ::testing::AssertionFailure() << "stale " << product.form << " at step " << site.tmpl;
        if (screen && written.at(expected) != groups)
          return ::testing::AssertionFailure() << "read incomplete overlay";
        if (!screen && !g.slots.at(use.slot).carried) {
          const auto& done = views.at(expected);
          if (done.rows != 2160 || done.tails != done.required)
            return ::testing::AssertionFailure() << "read incomplete Y10 at step " << site.tmpl << ": " << done.rows
                                                 << " rows, " << done.tails << "/" << done.required << " tails";
        }
        mask |= screen ? 32u : (1u << slot.component);
      } else if (use.access != gpu::Access::Read) {
        if (actual != work.node && use.access != gpu::Access::Write)
          return ::testing::AssertionFailure() << "lifetime starts with read-modify-write";
        if (screen) {
          ++counts.chunks;
          auto& done = written[work.node];
          if (site.chunk.begin != done || site.chunk.end <= done || site.chunk.end > groups ||
              use.access != (done ? gpu::Access::ReadWrite : gpu::Access::Write))
            return ::testing::AssertionFailure() << "incomplete screen coverage at " << done
                                                 << " chunk " << site.chunk.begin << ".." << site.chunk.end;
          done = site.chunk.end;
        } else {
          if (use.access != (views[work.node].rows ? gpu::Access::ReadWrite : gpu::Access::Write))
            return ::testing::AssertionFailure() << "wrong Y10 update access";
          if (slot.component == 4 && work.sizes.output_bytes.at(0).at(4) != g.slots.at(use.slot).bytes)
            return ::testing::AssertionFailure() << "Y10 producer and allocation disagree";
          mask |= 1u << slot.component;
        }
        actual = work.node;
      } else if (actual != work.node) {
        return ::testing::AssertionFailure() << "unexpected producer read";
      }
    }
    if (!fold) {
      if (!mask) continue;
      // Resolve initializes the full raster in row chunks. The view can
      // still change until every tail page has corrected all five planes.
      if (mask != 31u) return ::testing::AssertionFailure() << "missing Y10 write";
      auto& done = views[work.node];
      const auto& name = work.fragment->passes.at(site.tmpl).name;
      if (name == "resolve") {
        if (site.chunk.begin != done.rows || site.chunk.end <= done.rows || site.chunk.end > 2160)
          return ::testing::AssertionFailure() << "incomplete Y10 resolve at row " << done.rows;
        done.rows = site.chunk.end;
        done.required = work.sizes.bands;
      } else {
        if (name != "tail" || done.rows != 2160 || site.repetition != done.tails || done.tails >= done.required)
          return ::testing::AssertionFailure() << "unexpected Y10 update at page " << done.tails;
        ++done.tails;
      }
      continue;
    }
    ++counts.folds;
    auto& next = rows.at(site.tmpl);
    if (mask != (32u | 0b10111u) || site.region.x || site.region.width != 3840 || site.region.y != next)
      return ::testing::AssertionFailure() << "missing input or band";
    next += site.region.height;
  }
  if (!std::ranges::all_of(rows, [](Id n) { return n == 2160; }))
    return ::testing::AssertionFailure() << "incomplete exposure";
  return ::testing::AssertionSuccess();
}

// Preserve every input's owner and the screen order, but let the first
// composite band consume the view before its final tail correction.
void early_view(Instance copy, const Plan& plan, bool scene_cycle) {
  auto& u = copy.units.at(0);
  const auto first = plan.nodes.at(plan.picture).wiring.at(0).at(0).node;
  Id tail = UINT32_MAX;
  for (Id p = 0; p < u.passes.size(); ++p) {
    const auto& site = u.passes[p];
    if (site.kind != PassSite::Kind::Work) continue;
    const auto& work = copy.works.at(site.work);
    if (work.node == first && work.fragment->passes.at(site.tmpl).name == "tail") tail = p;
    if (work.node != plan.picture || site.tmpl != 0) continue;
    ASSERT_LT(tail, p);
    auto delay = [&](auto& passes) {
      std::rotate(passes.begin() + tail, passes.begin() + tail + 1, passes.begin() + p + 1);
    };
    delay(u.passes);
    delay(u.graph.passes);
    Counts bad;
    const auto result = verify(copy, plan, true, scene_cycle, bad);
    ASSERT_FALSE(result) << "fold before final Y10 update";
    EXPECT_NE(std::string(result.message()).find("incomplete Y10"), std::string::npos) << result.message();
    return;
  }
  FAIL() << "no first view read";
}

// Negative control: the second overlay writes before the last consumer of
// the first. Only rearrange the diagnostic copy, never run it.
void poison(Instance copy, const Plan& plan, bool scene_cycle) {
  early_view(copy, plan, scene_cycle);
  auto& unit = copy.units.at(0);
  const auto second = plan.nodes.at(plan.picture).wiring.at(1).at(1).node;
  Id last = UINT32_MAX;
  for (Id p = 0; p < unit.passes.size(); ++p) {
    const auto& site = unit.passes[p];
    if (site.kind != PassSite::Kind::Work) continue;
    const Id node = copy.works.at(site.work).node;
    if (node == plan.picture && site.tmpl == 0) last = p;
    if (node != second) continue;
    ASSERT_LT(last, p);
    std::swap(unit.passes[last], unit.passes[p]);
    std::swap(unit.graph.passes[last], unit.graph.passes[p]);
    Counts bad;
    const auto result = verify(copy, plan, true, scene_cycle, bad);
    ASSERT_FALSE(result);
    EXPECT_NE(std::string(result.message()).find("stale motion.overlay"), std::string::npos) << result.message();
    return;
  }
  FAIL() << "no second screen write";
}

// A middle cutoff with stored products has both kept and reissued views.
// Corrupt one fact at a time, leaving all producer and carry counts intact.
void poison_replay(Instance copy, const Plan& plan, Instance prior, Id cut, Id source) {
  auto& u = copy.units.at(0);
  auto& slots = u.graph.slots;
  Id carried = UINT32_MAX, other = UINT32_MAX, fresh = UINT32_MAX;
  for (Id i = 0; i < slots.size(); ++i) {
    const auto& s = u.slots.at(i);
    if (s.role != SlotSite::Role::Product || plan.products.at(s.index).form != kY10 || s.component != 4) continue;
    if (slots[i].carried) {
      other = carried;
      carried = i;
    } else if (s.node != source) {
      fresh = i;
    }
  }
  ASSERT_LT(fresh, slots.size());
  ASSERT_LT(other, slots.size());
  auto reject = [&](const char* defect) {
    Counts bad;
    EXPECT_FALSE(verify(copy, plan, false, false, bad, &prior, cut)) << defect;
  };
  auto& bytes = slots[fresh].bytes;
  const auto grown = bytes;
  bytes = 3840ull * 2160 / 16 * 64;
  reject("fresh sibling retained cold edge capacity");
  bytes = grown;
  std::swap(slots[carried].key, slots[other].key);
  reject("carried another view's edge store");
  std::swap(slots[carried].key, slots[other].key);
  slots[carried].bytes += 64;
  reject("changed the extent of a carried store");
  slots[carried].bytes -= 64;

  // Redirect a later write onto the carried allocation without changing
  // the apparent last segment recorded by the allocator.
  auto& g = prior.units.at(0).graph;
  const auto old = std::ranges::find(g.slots, slots[carried].key, &gpu::SlotDecl::key);
  ASSERT_NE(old, g.slots.end());
  const auto start = g.lists.at(g.segments.at(cut).firstList).firstPass;
  for (Id p = start; p < g.passes.size(); ++p) {
    const auto& pass = g.passes[p];
    for (Id j = 0; j < pass.useCount; ++j) {
      auto& use = g.uses.at(pass.firstUse + j);
      if (use.access == gpu::Access::Read || g.slots.at(use.slot).key != slots[fresh].key) continue;
      use.slot = Id(old - g.slots.begin());
      reject("prior write at or beyond cutoff");
      return;
    }
  }
  FAIL() << "no later edge write";
}

void replay(const Instance& in, const InstanceContext& ctx, bool screen_cycle, bool scene_cycle,
            const std::function<void(const Instance&)>& check = {}) {
  const auto& unit = in.units.at(0);
  const auto& plan = *ctx.plan;
  for (Id k : {0u, 3u, 7u}) {
    const Id source = plan.nodes.at(plan.picture).wiring.at(0).at(k).node;
    const auto j = std::ranges::find_if(unit.judged, [&](const auto& judge) {
      return in.works.at(judge.work).node == source;
    });
    ASSERT_NE(j, unit.judged.end());
    UnitOutcome out(unit.graph.segments.size());
    auto& v = out.at(j->segment).verdict;
    const Id index = in.works.at(j->work).capacities.at(1);
    ASSERT_EQ(in.capacities.at(index).role, "edges");
    v.retry = true;
    v.count = 1;
    v.demands[0] = {index, 3840ull * 2160 / 8};  // twice cold edge capacity
    const auto again = retry(in, std::span(&out, 1), ctx);
    ASSERT_TRUE(again.instance) << again.error;
    ASSERT_EQ(again.instance->units.size(), 1u);
    const auto& u = again.instance->units.at(0);
    ASSERT_EQ(u.continues, 0u);
    EXPECT_EQ(u.recycling.groups, unsigned(screen_cycle) + unsigned(scene_cycle)) << u.recycling.declined;
    Counts c;
    ASSERT_TRUE(verify(*again.instance, plan, screen_cycle, scene_cycle, c, &in, j->segment));
    if (!screen_cycle && !scene_cycle && k == 3)
      poison_replay(*again.instance, plan, in, j->segment, source);
    if (check) ASSERT_NO_FATAL_FAILURE(check(*again.instance));
    EXPECT_EQ(c.screen, screen_cycle ? 1u : 8u);
    EXPECT_EQ(c.scene, scene_cycle ? 5u : 40u);
    EXPECT_EQ(c.carried_scene + 5 * u.judged.size(), 40u);
    const auto writes = std::ranges::count_if(u.works, [&](Id i) {
      return again.instance->works.at(i).implementation == "fixture.shutter.strips";
    });
    EXPECT_EQ(c.carried_screen + writes, 8);
    EXPECT_EQ(c.chunks, writes * (ctx.device->deviceClass() == gpu::DeviceClass::AppleTile ? 21 : 1));
    std::cout << "retry step=" << k << " cut=" << j->segment << " y5=" << writes << " y10=" << u.judged.size()
              << " y5chunks=" << c.chunks << " carriedPick=" << c.pick << " foldPasses=" << c.folds << " scratch=" << u.reservation.scratch << '\n';
  }
}
}  // namespace shutter_order
