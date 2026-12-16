// Two chronological passes, with no retained producer output. Only a
// verified source's availability is simulated here; file lives elsewhere.
#pragma once
#include "support.h"

namespace palladion::pq {
inline void support_run(Scene& original, Scene& edit, int h, int first, int n,
                        size_t budget, bool pixels) {
  int w = h*16/9;
  const char* opt = std::getenv("PQ_PACK_FULL");
  bool pack_full = opt && !std::strcmp(opt,"1");
  auto grouping = std::getenv("PQ_GROUP");
  bool extra = grouping && !std::strcmp(grouping,"refine4");
  bool four = extra || (grouping && !std::strcmp(grouping,"floor4"));
  bool fit = four || (grouping && !std::strcmp(grouping,"auto"));
  unsigned group = fit ? 16 : grouping ? std::stoul(grouping) : 0;
  auto rescue = std::getenv("PQ_RESCUE");
  bool refine = rescue && !std::strcmp(rescue,"1");
  require(!refine || !group, "outline rescue requires old resources");
  SupportBook book(w,h,n,budget,group,fit,four ? 4 : 1,extra);
  ThreadPool pool(1);
  StripBuilder builder(pool), oracle(pool);
  auto get = [](Scene& src) -> PathResource {
    return [&src](const schema::Hash256& hash) {
      ir::Hash k;
      for (int j=0; j<32; ++j) k.bytes[j] = hash.bytes()->Get(j);
      return src.scene->resource(k).value();
    };
  };
  auto full = [&](Scene& src, const schema::FrameSnapshot& s) {
    require(s.overlay()->steps()->size() == 1, "multi-step");
    auto t = s.tier1();
    require(!t || ((!t->draws() || !t->draws()->size()) && (!t->cards() || !t->cards()->size())), "Tier1");
    OverlayLists lists;
    overlay_lists(s,w,h,get(src),kFlattenTolerance,lists);
    return lists;
  };
  auto snap = [](const std::vector<uint8_t>& data) -> const schema::FrameSnapshot& {
    return *flatbuffers::GetRoot<schema::FrameSnapshot>(data.data());
  };
  std::vector<ir::Hash> keys(n);
  std::cout << "arm,pos,key,route,stored,used,capacity,snapbytes,oldsnap,draws,actual,seg,dseg,tiles,dtiles,"
               "clear,lookups,hashes,seed_boxes,seed_points,comparisons,reads,stores,probes,changed,overlaps,"
               "points,gathered,attempted,full_prep,group,fingerprints,groups,old_expanded,outline_work,fit,floor,extra,tests,details,rescued\n";
  for (int pass=0; pass<2; ++pass) {
    auto& src = pass ? edit : original;
    std::optional<ir::Hash> previous;
    for (int i=0; i<n; ++i) try {
      auto data = src.scene->snapshot(first+i,1,src.diag).value();
      auto& s = snap(data);
      auto key = ir::frame_key(s);
      std::string route;
      bool stored = false;
      Charges c;
      size_t actual=0, count=0, seg=0, dseg=0, cells=0, dense=0, clear=0, oldbytes=0;
      if (!pass) keys[i] = key;
      if (pass && key == keys[i]) {
        route = "unchanged";
      } else if (previous && *previous == key) {
        if (!pass) stored = book.hold(i,key,c);
        route = "hold";
      } else if (!pass) {
        auto lists = full(src,s);
        auto& list = lists.steps.front();
        auto strips = fresh(builder,list);
        count = actual = list.draws.size();
        dense = cells = strips.tiles.size()/4;
        dseg = seg = strips.stats.segments;
        stored = book.add(i,s,key,list,c);
        route = "seed";
      } else {
        std::vector<uint8_t> old;
        std::optional<Revision> p;
        if (group) {
          // No access to the original evaluator on the candidate path.
          p = book.witness(i,s,get(src),&keys[i],key,max_strip,c,false,pack_full);
        } else if (book.has(i,keys[i],c)) {
          old = original.scene->snapshot(first+i,1,original.diag).value();
          oldbytes = old.size();
          auto prior = get(original);
          p = book.patch(i,snap(old),s,get(src),&keys[i],key,max_strip,c,false,pack_full,
                         refine ? &prior : nullptr);
        } else c.reason = "absent";
        route = c.reason;
        actual = c.changed + c.overlaps;
        StripBuffer patch;
        std::optional<Rank> rank;
        if (p && !p->dirty.empty()) {
          require(p->selected.draws.size() == actual, "selection count");
          auto built = fresh(builder,p->selected);
          seg = built.stats.segments;
          patch = compact(built,p->dirty);
          cells = p->dirty.size();
          rank.emplace(size_t(w/64)*(h/4),p->dirty);
        }
        // Fresh preparation, only AFTER the candidate decision. On refusal
        // charge any attempted expansion in addition to a full fresh build.
        auto current = full(src,s);
        auto& list = current.steps.front();
        count = list.draws.size();
        auto control = fresh(oracle,list);
        dseg = control.stats.segments;
        dense = control.tiles.size()/4;
        if (!p) {
          actual += count;
          seg = dseg;
          cells = dense;
        } else {
          if (group) old = original.scene->snapshot(first+i,1,original.diag).value();  // oracle only
          auto prior = full(original,snap(old));
          auto base = fresh(oracle,prior.steps.front());
          verify(control,base,patch,rank ? &*rank : nullptr,true,pool,pixels);
          for (size_t k=0;k<p->dirty.size();++k)
            clear += !patch.tiles[4*k+1] && base.tiles[4*p->dirty[k]+1] != 0;
        }
      }
      previous = key;
      std::cout << (pass?"edit":"seed") << ',' << first+i << ',' << key.hex() << ',' << route
                << ',' << stored << ',' << book.used() << ',' << book.bytes() << ',' << data.size()
                << ',' << oldbytes << ',' << count << ',' << actual << ',' << seg << ',' << dseg
                << ',' << cells << ',' << dense << ',' << clear << ',' << c.lookups << ',' << c.hashes
                << ',' << c.seed_boxes << ',' << c.seed_points << ',' << c.comparisons << ',' << c.reads
                << ',' << c.stores << ',' << c.probes << ',' << c.changed << ',' << c.overlaps
                << ',' << c.points << ',' << c.gathered << ',' << c.attempted << ',' << c.full_prep
                << ',' << book.stride(i) << ',' << c.fingerprints << ',' << c.groups
                << ',' << c.old_expanded << ',' << c.outline_work << ',' << fit << ',' << (four ? 4 : 1) << ',' << c.extra << ',' << c.tests
                << ',' << c.details << ',' << c.rescued << '\n';
    } catch (...) {
      std::cerr << "support pass " << pass << " position " << first+i << ": ";
      throw;
    }
  }
}
}  // namespace palladion::pq
