#include "worker_input.h"
#include "program.h"
#include <iostream>
#include <memory_resource>

namespace palladion::pq {
using Prep=eval::ExprPathPrep;
using PointIn=eval::Point;
using U=uint32_t;
using Bits=uint64_t;
// Borrow the open graph and its tables for one Worker lifetime. The
// executable never changes compilation, package validation, or Plan 0.
using Demand=__uint128_t;
using Op=eval::ExprOp;
constexpr size_t budget=4u<<20;
struct Cap : std::pmr::memory_resource {
  size_t limit,live=0,peak=0;
  explicit Cap(size_t n):limit(n) {}
  void* do_allocate(size_t n,size_t align) override {
    if (n>limit-live) throw std::bad_alloc();
    auto p=std::pmr::new_delete_resource()->allocate(n,align);
    live+=n;
    peak=std::max(peak,live);
    return p;
  }
  void do_deallocate(void* p,size_t n,size_t align) override {
    live-=n;
    std::pmr::new_delete_resource()->deallocate(p,n,align);
  }
  bool do_is_equal(const memory_resource& x) const noexcept override {return this==&x;}
};
template<class T> using Vec=std::pmr::vector<T>;

struct Work {
  Bits nodes=0, nonleaf=0, special=0;
  void operator+=(Work b) { nodes+=b.nodes; nonleaf+=b.nonleaf; special+=b.special; }
};
struct Totals : Work {
  Work raw,folded,joint;
  Bits calls=0,outputs=0,guards=0,blocks=0,runs=0;
  Bits changed=0,changed_folded=0,changed_made=0,changed_special=0,changed_made_special=0;
  Bits discovery=0,edges=0,outputs_seen=0;
};
struct FieldPlan {
  // A dependency's consumers include every consumer of its user.
  // Descending mask therefore orders unequal dependencies. At the
  // same mask evaluate constants, then drivers, then their field.
  enum Stage : U { Fixed,Driver,Field };
  struct Watch { U i; bool leaf; Bits last=0; };
  struct Bundle {
    Demand mask;
    Stage stage;
    Vec<U> code;
    Vec<Watch> guards;
    Work cost;
    bool valid=false;
    int last=-1; // joint control only
    Bundle(Demand m,Stage s,Cap* c):mask(m),stage(s),code(c),guards(c) {}
  };
  struct Info {
    Demand mask=0;
    U uses=0;
    bool dynamic=false,driver=false;
    Stage stage() const { return !dynamic ? Fixed : driver ? Driver : Field; }
  };
  const eval::Graph& graph;
  Cap mem;
  Vec<double> values{&mem};
  using Id=std::pair<Demand,U>;
  std::pmr::map<Id,Bundle> tape{&mem};
  std::array<const Prep*,128> paths{};
  Vec<Bundle*> calls{&mem};
  std::array<size_t,129> start{};
  unsigned count=0;
  bool ready=false,unsupported=false;
  Totals stats;
  // Diagnostics are only used to count the comparisons; not for admission.
  std::array<bool,128> called{};
  int frame=0;
  Work last_made,last_folded;
  std::map<const Prep*,std::vector<double>> oracle;
  explicit FieldPlan(const eval::Graph& g,size_t limit=budget)
      :graph(g),mem(limit>sizeof(*this)?limit-sizeof(*this):0) {}
  void add(const Prep& p) {
    if (count==paths.size()) unsupported=true;
    else paths[count++]=&p;
  }
  static auto args(const eval::ExprNode& n) { return std::array{n.a,n.b,n.c}; }
  void build() try {
    if (unsupported) return;
    if (!count) { ready=true; return; }
    const auto& g=graph.nodes;
    Vec<Info> info(g.size(),&mem);
    values.resize(g.size());
    for (unsigned j=0;j<count;++j) for (U o:paths[j]->points) {
      info[o].mask|=Demand{1}<<j;
      ++stats.outputs_seen;
    }
    for (size_t i=g.size();i--;) {
      ++stats.discovery;
      if (!info[i].mask) continue;
      if (eval::op_row(g[i].op).flags&eval::kLoop || g[i].op==Op::Param) return;
      for (U o:args(g[i])) if (o!=eval::kNone) {
        info[o].mask|=info[i].mask;
        ++info[o].uses;
        ++stats.edges;
      }
    }
    for (size_t i=0;i<g.size();++i) {
      ++stats.discovery;
      if (!info[i].mask) continue;
      auto& a=info[i];
      const auto& n=g[i];
      a.dynamic=n.op==Op::Time || n.op==Op::Read || n.op==Op::RuntimeInput;
      a.driver=a.dynamic || a.uses>=16;
      for (U o:args(n)) if (o!=eval::kNone) a.dynamic|=info[o].dynamic;
    }
    for (size_t i=g.size();i--;) {
      ++stats.discovery;
      if (info[i].driver)
        for (U o:args(g[i])) if (o!=eval::kNone) info[o].driver=true;
    }
    auto id=[](Info a)->Id{return {~a.mask,a.stage()};};
    for (U i=0;i<g.size();++i) {
      ++stats.discovery;
      auto a=info[i];
      if (!a.mask) continue;
      auto& b=tape.try_emplace(id(a),a.mask,a.stage(),&mem).first->second;
      b.code.push_back(i);
      auto op=g[i].op;
      auto& row=eval::op_row(op);
      b.cost+=Work{1,row.arity!=0,(op>=Op::Pow && op<=Op::Log)};
      if (!row.arity && a.dynamic) b.guards.push_back({i,true});
      for (U o:args(g[i])) if (o!=eval::kNone && info[o].dynamic && id(info[o])!=id(a)) {
        require(id(info[o])<id(a),"backedge");
        b.guards.push_back({o,false});
      }
    }
    for (auto& [k,b]:tape) {
      auto& v=b.guards;
      std::ranges::sort(v,{},&Watch::i);
      v.erase(std::unique(v.begin(),v.end(),[](auto& a,auto& b){return a.i==b.i;}),v.end());
    }
    for (unsigned j=0;j<count;++j) {
      start[j]=calls.size();
      for (auto& [k,b]:tape) if (b.mask&(Demand{1}<<j)) calls.push_back(&b);
    }
    start[count]=calls.size();
    ready=true;
  } catch (const std::bad_alloc&) { ready=false; }

  static double leaf(const eval::ExprNode& n, PointIn pt) {
    switch(n.op) {
      case Op::Time: return pt.time;
      case Op::Read: return pt.reads[n.index];
      case Op::RuntimeInput: return pt.inputs[n.index];
      case Op::Const: return n.value;
      default: throw std::logic_error("unbound leaf");
    }
  }
  void execute(const Bundle& b,PointIn pt) {
    for (U i:b.code) {
      const auto& n=graph.nodes[i];
      const auto& row=eval::op_row(n.op);
      eval::OpContext ctx{n.value,n.index,-1,nullptr};
      if (n.op==Op::Sampled) ctx.table=graph.tables.at(n.resource).get();
      double x[3];
      if (!row.arity) x[0]=leaf(n,pt);
      else {
        auto operands=args(n);
        for (U j=0;j<row.arity;++j) x[j]=values[operands[j]];
      }
      values[i]=row.value(x,ctx);
    }
  }
  bool eval_path(const Prep& p,PointIn pt,std::span<double> out) {
    if (!ready) return false;
    unsigned j=0;
    while (j<count && paths[j]!=&p) ++j;
    if (j==count) return false;
    ++stats.calls;
    stats.outputs+=out.size();
    last_made=last_folded={};
    for (size_t at=start[j];at<start[j+1];++at) {
      auto& b=*calls[at];
      ++stats.blocks;
      stats.raw+=b.cost;
      if (!called[j] || b.stage!=Fixed) last_folded+=b.cost;
      if (b.last<0 || (b.stage!=Fixed && b.last!=frame)) stats.joint+=b.cost;
      b.last=frame;
      bool do_run=!b.valid;
      for (auto& w:b.guards) {
        ++stats.guards;
        auto x=std::bit_cast<Bits>(w.leaf?leaf(graph.nodes[w.i],pt):values[w.i]);
        do_run|=x!=w.last;
        w.last=x;
      }
      if (do_run) {
        execute(b,pt);
        b.valid=true;
        ++stats.runs;
        last_made+=b.cost;
      }
    }
    stats.folded+=last_folded;
    static_cast<Work&>(stats)+=last_made;
    called[j]=true;
    for (size_t i=0;i<out.size();++i) out[i]=values[p.points[i]];
    return true;
  }
  void audit(const Prep& p,const std::vector<double>& fresh) {
    auto [it,first]=oracle.try_emplace(&p);
    auto& prev=it->second;
    if (!first && !fresh.empty() && std::memcmp(prev.data(),fresh.data(),fresh.size()*8)) {
      ++stats.changed;
      stats.changed_folded+=last_folded.nodes;
      stats.changed_made+=last_made.nodes;
      stats.changed_special+=last_folded.special;
      stats.changed_made_special+=last_made.special;
    }
    prev=fresh;
  }
  void print(const char* side,size_t n,scene::MemoCounts geometry) const {
    const auto& s=stats;
    std::cout<<side<<'\t'<<n<<'\t'<<geometry.hits<<'\t'<<geometry.misses
             <<'\t'<<count<<'\t'<<s.calls<<'\t'<<s.outputs;
    for (auto member:{&Work::nodes,&Work::nonleaf,&Work::special}) {
      std::cout<<'\t'<<s.raw.*member;
      if (member!=&Work::special) std::cout<<'\t'<<s.folded.*member;
      std::cout<<'\t'<<s.joint.*member<<'\t'<<s.*member;
    }
    std::cout<<'\t'<<s.guards<<'\t'<<s.blocks<<'\t'<<s.runs
             <<'\t'<<s.changed<<'\t'<<s.changed_folded<<'\t'<<s.changed_made
             <<'\t'<<s.changed_special<<'\t'<<s.changed_made_special
             <<'\t'<<s.discovery<<'\t'<<s.edges<<'\t'<<s.outputs_seen
             <<'\t'<<sizeof(*this)+mem.live<<'\t'<<sizeof(*this)+mem.peak<<'\n';
  }
};

// A single graph shared by distinct per-consumer programs. Exercise
// operand changes inside one instant, don't assume time is a full key.
void field_controls() {
  eval::Builder b;
  auto t=b.time(), x=b.read(0), a=b.runtime_input(0);
  auto gate=floor(t)+a;
  Prep first,second;
  for (int i=0;i<96;++i) {
    auto y=sin(gate+double(i));
    first.points.insert(first.points.end(),{x.id,y.id});
    second.points.insert(second.points.end(),{x.id,(y*2).id});
  }
  for (auto p:{&first,&second}) {
    std::string error;
    auto program=eval::Program::compile(b.graph,p->points,0,1,error);
    require(bool(program),error);
    p->program=std::make_shared<eval::Program>(std::move(*program));
    p->per_instant=true;
  }
  FieldPlan plan(b.graph);
  plan.add(first); plan.add(second); plan.build();
  auto test=[&](const Prep& p,double time,double read,double input) {
    PointIn pt{time,{&input,1},{},{&read,1}};
    std::vector<double> ref(p.points.size()),out(ref.size());
    p.program->evaluate(pt,ref);
    require(plan.eval_path(p,pt,out),"unexpected fallback");
    require(!std::memcmp(ref.data(),out.data(),out.size()*8),"driver missed a live operand");
  };
  test(first,0.1,0.,1.);
  test(second,0.1,-0.,1.);
  test(second,0.8,4.,1.);
  require(plan.stats.special==96,"recomputed shared or held sine field");
  test(first,0.8,4.,-4.);
  test(second,1.8,4.,-4.);
  test(first,0.1,-0.,1.);
  require(plan.stats.special==384,"A/B/A or input cut");
  // The same bindings with a consumer above bit 63. Reject truncation.
  std::array<Prep,65> high;
  FieldPlan wide(b.graph);
  for (auto& p:high) { p=first; wide.add(p); }
  wide.build();
  double v=9;
  std::vector<double> out(first.points.size());
  require(wide.eval_path(high.back(),{0.,{&v,1},{},{&v,1}},out) &&
          out.front()==9 && wide.stats.special==96,"lost high consumer");
  FieldPlan small(b.graph,1);
  small.add(first); small.build();
  require(!small.ready,"over-budget compilation");
  std::cout<<"driver controls passed\n";
}
// A stock invocation gives an oracle at precisely the reads consumed by
// this geometry step. Pass candidate points on to the real caller.
thread_local FieldPlan* current_plan=nullptr;
void points(const Prep& prep,PointIn pt,std::span<double> out) {
  if (!current_plan || !prep.per_instant) return prep.program->evaluate(pt,out);
  std::vector<double> fresh(out.size());
  prep.program->evaluate(pt,fresh);
  require(current_plan->eval_path(prep,pt,out),"unpriced fallback");
  require(out.empty() || !std::memcmp(out.data(),fresh.data(),out.size_bytes()),"path mismatch");
  current_plan->audit(prep,fresh);
}

void trial(const char* file,const char* side) {
  Source src(file);
  const auto& e=*src.opened->impl().e;
  FieldPlan plan(e.graph);
  for (auto& n:e.nodes) if (n.expr_path.per_instant) plan.add(n.expr_path);
  plan.build();
  if (!plan.ready) {
    std::cerr<<"unsupported: count="<<plan.count<<" limit="<<plan.unsupported
             <<" nodes="<<e.graph.nodes.size()<<" peak="<<plan.mem.peak<<'\n';
    throw std::runtime_error("plan unsupported; no extrapolation");
  }
  auto size=src.opened->duration();
  for (int i=0;i<size;++i) {
    plan.frame=i;
    current_plan=&plan;
    auto f=src.describe(i);
    current_plan=nullptr;
    auto data=scene::to_snapshot(*f);
    std::cout<<"K\t"<<side<<'\t'<<i<<'\t'<<ir::frame_key(snap(data)).hex()<<'\n';
  }
  auto g=src.worker->counts().geometry;
  plan.print(side,size,g);
}
}
#include "pq-expr.inc"
int main(int argc,char** argv) try {
  if (argc==2 && std::string_view(argv[1])=="--controls") palladion::pq::field_controls();
  else {
    palladion::pq::require(argc==3,"expected original and revision");
    palladion::pq::trial(argv[1],"cold");
    palladion::pq::trial(argv[2],"revision");
  }
} catch (const std::exception& e) {
  std::cerr<<e.what()<<'\n';
  return 1;
}
