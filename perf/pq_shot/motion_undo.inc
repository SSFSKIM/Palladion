// Optional reversible receiver. Keep the original merge and cell schedule
// except for old-only cells that already have a static answer at the sink.
// Packet ID bit 31 means "contains motion", NOT "visibly different".
// The sink never sees Exposure, contacts, producer geometry or the oracle.
using Patch=std::array<Received,16>;
using Debt=std::bitset<cells>;
using UndoCost=Result::UndoCost;
static_assert(sizeof(Patch)==128 && cells<UINT16_MAX);

struct Reversible {
  static constexpr uint16_t unknown=UINT16_MAX;
  static constexpr Word moving=1u<<31;
  std::vector<Received> canvas;
  // Zero is currently static. Other than the cold-start sentinel, this
  // is a 1-based stable slot. Released slots link through their first
  // colour word, so overlapping cells need no payload compaction.
  std::array<uint16_t,cells> at{};
  std::vector<Patch> pool;
  uint16_t free=0;
  Word next=0, remaining=0;
  size_t live=0, peak=0;
  bool cold=false;

  void begin(bool full,UndoCost& c) {
    canvas.resize(pixels);
    cold=full;
    next=0;
    peak=capacity(pool);
    if (cold) {
      at.fill(0);
      c.map_writes+=cells;
      pool.clear();
      free=0;
      live=0;
    }
    remaining=Word(live);
  }

  void put(Word id,const Patch& row) {
    for (Word i=0;i<16;++i) canvas[index(id,i)]=row[i];
  }

  // Absence restores the original underlay. No extra IDs or leave list.
  void advance(Word end,UndoCost& c) {
    check(next<=end && end<=cells,"unordered reversible packet");
    if (cold) check(next==end,"missing seed");
    for (;remaining && next<end;++next) {
      ++c.map_reads;
      auto& slot=at[next];
      if (!slot) continue;
      check(slot!=unknown,"cold underlay was not supplied");
      auto& row=pool.at(slot-1);
      put(next,row);
      row[0].rgba=free;
      c.map_io+=sizeof(Word);
      free=slot;
      slot=0;
      ++c.map_writes;
      ++c.restored;
      --remaining;
      --live;
    }
    next=end;
  }

  void packet(Word address,const Patch& row,UndoCost& c) {
    const Word id=address&~moving;
    const bool active=address&moving;
    check(id<cells,"undo address");
    advance(id,c);
    ++next;
    auto& slot=at[id];
    ++c.map_reads;
    if (cold) {
      if (active) {
        slot=unknown;
        ++c.map_writes;
        ++live;
      }
    } else if (slot) {
      check(remaining!=0,"stale occupancy");
      --remaining;
      if (!active) {
        check(slot==unknown,"redundant explicit restore");
        slot=0;
        ++c.map_writes;
        ++c.debt;
        --live;
      }
      // An intermediate moving picture must never replace a saved base.
    } else {
      check(active,"unsolicited static overwrite");
      if (free) {
        slot=free;
        free=uint16_t(pool.at(slot-1)[0].rgba);
        c.map_io+=sizeof(Word);
      } else {
        const auto before=capacity(pool);
        const bool growth=pool.size()==pool.capacity();
        pool.emplace_back();
        c.growth+=sizeof(Patch); // value initialization of new slot
        if (growth) {
          peak=std::max(peak,before+capacity(pool));
          c.growth+=2*before;
        }
        slot=uint16_t(pool.size());
      }
      ++live;
      ++c.map_writes;
      auto& saved=pool.at(slot-1);
      for (Word i=0;i<16;++i) saved[i]=canvas[index(id,i)];
      ++c.saved;
    }
    put(id,row);
  }

  void finish(UndoCost& c) {
    advance(cells,c);
    check(!remaining,"missing old cells");
    c.active=live;
    c.map_io+=sizeof(uint16_t)*(c.map_reads+c.map_writes);
    c.copies=2*sizeof(Patch)*(c.saved+c.restored);
    c.receiver=sizeof(*this)-sizeof(canvas)+peak;
  }
};

// No lookup into receiver slots: initial dynamic cells are owed a
// one-time explicit restore until first departure. A new admission,
// broad refusal or aborted transaction must invalidate both ends.
struct ReversibleSink : Observer {
  const Exposure& e;
  Debt& debt;
  Reversible& receiver;
  UndoCost& cost;
  Patch row;
  ReversibleSink(const Truth& truth,const Exposure& frame,Debt& due,Reversible& target,UndoCost& c)
      : Observer{truth,target.canvas,false},e(frame),debt(due),receiver(target),cost(c) {}
  bool want_restore(Word id) const {
    ++cost.debt_queries;
    return debt.test(id);
  }
  void pixel(Word p,Word tag,const Sample& s) {
    Observer::pixel(p,tag,s);
    const Word x=p%width,y=p/width,id=y/4*cols+x/4,i=(y%4)*4+x%4;
    row[i]={s.rgba,tag};
    if (i!=15) return;
    const bool active=e.current[id]!=0;
    // Hot active never changes the obligation: a static predecessor
    // permits saving, whereas an unbroken cold overlay still owes it.
    if (e.cold && active) {
      debt.set(id);
      ++cost.debt_updates;
    } else if (!e.cold && !active) {
      debt.reset(id);
      ++cost.debt_updates;
    }
    receiver.packet(id|(active ? Reversible::moving : 0),row,cost);
  }
};

struct UndoTrial {
  Reversible sink;
  Debt owed;
  bool valid=false;
  // Oracle only. Never read by merge, ReversibleSink or Reversible.
  std::vector<Raw> static_truth;
  void invalidate() { valid=false; }

  void visit(const Exposure& e,const Truth& truth,const std::vector<Received>& reference,Result& result) {
    check(e.cold || valid,"undo without receiver");
    valid=false;
    if (e.cold) owed.reset();
    const Debt old=owed; // evidence only
    auto& c=result.undo;
    sink.begin(e.cold,c);
    ReversibleSink observer(truth,e,owed,sink,c);
    const auto w=merge<8>(e,observer);
    sink.finish(c);
    c.wire=result.label_bytes+(sizeof(Patch)+sizeof(Word))*w.emitted;
    c.sender=sizeof(owed)+sizeof(Patch);
    c.sites=w.sites;
    c.source=w.source_bytes();
    c.merges=w.comparisons;
    c.resets=w.resets;
    c.applications=w.applications;
    c.held_reads=w.held_reads;
    c.raw_comparisons=w.raw_comparisons;
    c.closures=w.closures;
    c.pictures=w.pictures;
    c.pending=owed.count();
    check(c.debt==w.restored && c.restored+c.debt==result.restored &&
          w.emitted+c.restored==result.emitted && w.sites+16*c.restored==result.sites &&
          c.wire+132*c.restored==result.wire_bytes,"undo restoration schedule");
    static_truth.resize(pixels);
    for (Word id=0;id<cells;++id) {
      const bool active=e.current[id]!=0;
      check(active==bool(sink.at[id]) && owed.test(id)==(sink.at[id]==Reversible::unknown),
            "undo state disagreement");
      for (Word i=0;i<16;++i) {
        const Word p=index(id,i);
        if (sink.canvas[p].rgba!=reference[p].rgba || sink.canvas[p].owner!=reference[p].owner)
          mismatch("undo receiver",p,0);
        if (active) continue;
        if (!e.cold && e.previous[id] && !old.test(id))
          for (Word k=0;k<8;++k)
            if (truth.raw[p][k]!=static_truth[p]) mismatch("undo static proof",p,k);
        static_truth[p]=truth.raw[p][0];
      }
    }
    valid=true;
  }
};
