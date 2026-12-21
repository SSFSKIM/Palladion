#pragma once
// Private, single driver TU, normal IEEE arithmetic and no contraction.
// Reuse *only* cubic centre-sampling work, never a translated outline.
#include <algorithm>
#include <array>
#include <bit>
#include <cfenv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>
#include "palladion/curve/flatten.h"
#include "palladion/curve/stroke.h"
#include "palladion/render/tier0/strips.h"

namespace palladion::pq::cubic {
using namespace palladion::curve;
static_assert(std::numeric_limits<double>::is_iec559 && std::numeric_limits<double>::digits==53 &&
              std::numeric_limits<float>::is_iec559 && std::numeric_limits<float>::digits==24);
#include "stroke-types.inc"

// In the SHA-pinned CurveFlattener, with these restrictions:
//
// * Inputs are the real binary32 device controls AFTER seam and handle
//   snaps. On a 2^-18 lattice with |x|,|y|<4096, coordinates require
//   at most 30 magnitude bits. Difference keys are exact, not estimates.
//   For a cusp-free curve subcurve(0,1) reproduces the original controls
//   exactly: split at 1 only subtracts and adds these lattice values.
//   Exclude negative zero to preserve signs, including zero differences.
// * cusps() uses only first differences. Its roots, sqrt and threshold
//   tests therefore see identical operands; never reuse a cusp split.
//   Each level of midpoint subdivision costs at most three more bits.
//   Through depth 6 even the absolute-coordinate second differences in
//   steps() fit in 30+18+2 bits; intermediates are exact binary64. Hence
//   the two placements have the same differences at the root and, by
//   induction, at every visited child. turns_too_far, steps, sqrt, ceil
//   and endpoint choices see the same inputs (same width and tolerance).
//   A deeper tree is never published, even if it returns few samples.
// * sample()'s derivatives depend on first through third differences
//   (even its absolute-coordinate third difference fits in 33 bits).
//   The same t, exact differences and operation order imply the same
//   derivative tests, normalization and collinear tangent snap. Store
//   only ordinary two-sided tangents. Bernstein POSITIONS do not have
//   this property: replay the absolute expression, then the endpoint
//   overwrite. Do not move a translation through that expression.
// * All endpoint tangents, smoothness, Poly::push equality/merging,
//   crossings and reversals, joins, caps, arcs, signed area decisions
//   and final float narrowing still run at the actual placement.
class Tape {
  using Key=std::array<uint32_t,8>;
  struct Entry { Key key; uint32_t start=0,count=0,nodes=0; };
  struct Knot { double t; V2 direction; };
  static constexpr size_t slots=8192,limit=131072;
  static_assert(slots*sizeof(Entry)+limit*sizeof(Knot)<(4u<<20));
  std::vector<Entry> table;
  std::vector<Knot> knots;
  Entry* pending=nullptr;
  std::array<double,256> times;
  size_t used=0,nodes=0;
  Key key{};
  bool cusp=false,deep=false;

  bool legKey(const Point* cp) {
    int32_t q[4][2];
    for (size_t k=0;k<4;++k) {
      for (size_t axis=0;axis<2;++axis) {
        const float x=axis?cp[k].y:cp[k].x;
        if (!(std::abs(x)<4096) || (x==0 && std::signbit(x))) return false;
        const double scaled=double(x)*0x1p18;
        const int32_t v=int32_t(scaled);
        if (double(v)!=scaled) return false;
        q[k][axis]=v;
        if (k) key[2*k+axis]=uint32_t(v-q[k-1][axis]);
      }
    }
    return true;
  }

  Entry* find() {
    if (table.empty()) {
      table.resize(slots);
      knots.reserve(limit);
    }
    uint32_t h=2166136261u;
    for (auto w:key) h=(h^w)*16777619u;
    h=(h^(h>>16))*0x7feb352du;
    h^=h>>15;
    for (unsigned i=0;i<8;++i) {
      ++bill.probes;
      auto& e=table[(h+i)%slots];
      if (!e.count) return &e;
      ++bill.compares;
      if (e.key==key) return &e;
    }
    return nullptr; // bounded collision chain: run stock
  }

 public:
  struct {
    size_t strokes=0,curves=0,other=0,domain=0,keys=0,probes=0,compares=0;
    size_t hits=0,entries=0,saved=0,cusps=0,deep=0,irregular=0,capacity=0;
    size_t actual_nodes=0,avoided_nodes=0,samples=0,replayed=0;
    size_t audits=0,audit_points=0,audit_peak=0,heap=0;
  } bill;

  void begin(float width,float tolerance) {
    if (!bill.strokes && std::fegetround()!=FE_TONEAREST)
      throw std::runtime_error("stroke replay rounding mode");
    ++bill.strokes;
    key[0]=std::bit_cast<uint32_t>(width);
    key[1]=std::bit_cast<uint32_t>(tolerance);
  }

  bool replay(const Point* cp,int n,std::vector<Sample>& out) {
    if (!out.empty()) throw std::logic_error("nonempty cubic scratch");
    pending=nullptr;
    nodes=used=0;
    cusp=deep=false;
    if (n!=4) {++bill.other; return false;}
    ++bill.curves;
    if (!legKey(cp)) {++bill.domain; return false;}
    ++bill.keys;
    auto* e=find();
    if (!e) {++bill.capacity; return false;}
    if (!e->count) {pending=e; return false;}
    ++bill.hits;
    bill.avoided_nodes+=e->nodes;
    bill.replayed+=e->count;
    const V2 q[]={v2(cp[0]),v2(cp[1]),v2(cp[2]),v2(cp[3])};
    for (size_t i=0;i<e->count;++i) {
      const auto& knot=knots[e->start+i];
      const double t=knot.t,u=1-t;
      Sample s;
      s.p=q[0]*(u*u*u)+q[1]*(3*u*u*t)+q[2]*(3*u*t*t)+q[3]*(t*t*t);
      s.t_in=s.t_out=knot.direction;
      out.push_back(s);
    }
    out.back().p=q[3];
    return true;
  }

  void roots(int nc) { cusp=nc!=0; }
  void node(int depth) { ++nodes; ++bill.actual_nodes; deep|=depth>6; }
  void mark(double t) {
    ++bill.samples;
    if (pending && used<times.size()) times[used++]=t;
  }
  void learn(const std::vector<Sample>& out) {
    if (!pending) return;
    if (cusp) {++bill.cusps; return;}
    if (deep) {++bill.deep; return;}
    if (out.size()>times.size() || out.size()>limit-knots.size()) {++bill.capacity; return;}
    if (used!=out.size() || !used) throw std::logic_error("cubic parameter capture");
    for (const auto& s:out)
      if (!s.tangent || s.cusp || std::memcmp(&s.t_in,&s.t_out,sizeof(V2))) {
        ++bill.irregular;
        return;
      }
    *pending={key,uint32_t(knots.size()),uint32_t(used),uint32_t(nodes)};
    for (size_t i=0;i<used;++i) knots.push_back({times[i],out[i].t_in});
    bill.saved+=used;
    ++bill.entries;
  }
  void release(size_t expected) {
    const auto& b=bill;
    if (b.audits!=expected || b.strokes!=expected ||
        b.curves!=b.domain+b.hits+b.entries+b.cusps+b.deep+b.irregular+b.capacity)
      throw std::logic_error("stroke replay accounting");
    bill.heap=table.capacity()*sizeof(Entry)+knots.capacity()*sizeof(Knot);
    pending=nullptr;
    std::vector<Entry>().swap(table);
    std::vector<Knot>().swap(knots);
  }
  void report(int frame,const char* arm) const {
    const auto& b=bill;
    std::cout<<"strokeReplay frame="<<frame<<" arm="<<arm<<" strokes="<<b.strokes
             <<" cubics="<<b.curves<<" quadratics="<<b.other<<" domain="<<b.domain
             <<" keys="<<b.keys<<" key_B="<<b.keys*sizeof(Key)<<" probes="<<b.probes
             <<" compare_bound_B="<<2*b.compares*sizeof(Key)<<" hits="<<b.hits
             <<" entries="<<b.entries<<" cusp="<<b.cusps<<" deep="<<b.deep
             <<" irregular="<<b.irregular<<" capacity="<<b.capacity
             <<" cusp_tests="<<b.curves+b.other-b.hits<<" avoided_cusp_tests="<<b.hits
             <<" nodes="<<b.actual_nodes<<" avoided_nodes="<<b.avoided_nodes
             <<" samples="<<b.samples<<" replay_positions="<<b.replayed
             <<" entry_init_B="<<(b.heap?slots*sizeof(Entry):0)
             <<" entry_write_B="<<b.entries*sizeof(Entry)<<" knot_write_B="<<b.saved*sizeof(Knot)
             <<" knot_read_B="<<b.replayed*sizeof(Knot)<<" gate_includes_B="<<sizeof(*this)
             <<" extra_heap_B="<<b.heap<<" audit_only_strokes="<<b.audits
             <<" audit_only_points="<<b.audit_points<<" audit_only_peak_path_B="<<b.audit_peak<<'\n';
  }
};

Path expanded(Tape&,const Path&,const StrokeStyle&,float);
#include "stroke-body.inc"

inline void requireSame(const Path& candidatePath,const Path& reference) {
  static_assert(sizeof(Point)==2*sizeof(float));
  const auto& a=candidatePath.points();
  const auto& b=reference.points();
  if (candidatePath.verbs()!=reference.verbs() || a.size()!=b.size() ||
      (!a.empty() && std::memcmp(a.data(),b.data(),a.size()*sizeof(Point))))
    throw std::runtime_error("stroke replay outline mismatch");
}

inline Path audited(Tape& tape,const Path& local,const Affine& scene,const Path& device,
                    const StrokeStyle& style,float tolerance) {
  tape.begin(style.width,tolerance);
  Path result=candidate(tape,local,scene,device,style,tolerance);
  // No lookup or cache mutation by the independent stock path. Compare
  // only after committing the candidate; a failure aborts, never repairs.
  const Path reference=curve::stroke_draw(local,scene,device,style,tolerance);
  requireSame(result,reference);
  ++tape.bill.audits;
  tape.bill.audit_points+=reference.points().size();
  tape.bill.audit_peak=std::max(tape.bill.audit_peak,sizeof(Path)+reference.points().capacity()*sizeof(Point)
                                +reference.verbs().capacity()*sizeof(Verb));
  return result;
}
} // namespace palladion::pq::cubic

#include "stroke_replay_test.h"
