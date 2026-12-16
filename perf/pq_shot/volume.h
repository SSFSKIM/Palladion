// Second control: sweep (x,time) per scanline. Equal group matrices and positive
// alpha over all enabled positions are checked before reading any geometry.
#pragma once
#include <cstring>
struct Period { U begin,end; };
static void volume(const List& l,int w,int h,const vector<U>& frames,const Grammar& original,
                   const vector<Sums>& base,const vector<Sums>& revision) {
  U n=frames.size();
  vector<vector<Period>> on(l.h.ng);
  vector<Group> state(l.h.ng);
  L checked=0, ranges=0;
  for(U j=0;j<l.h.ng;++j) for(U f=0;f<n;++f) {
    Group step=l.groups.at(frames[f]*l.h.ng+j);
    ++checked;
    if(!step.alpha) continue;
    if(on[j].empty()) state[j]=step;
    else if(memcmp(&state[j],&step,sizeof step)) {
      cout<<"volume refused changing group. groupReads="<<checked<<endl;
      return;
    }
    if(on[j].empty() || on[j].back().end!=f) {
      on[j].push_back({f,f+1});
      ++ranges;
    } else ++on[j].back().end;
  }
  Grammar v;
  ++v.generation;
  Sweep sweep(w,h,v.c);
  Snapshot s;
  s.ink.resize(l.draws.size()); s.style.resize(l.draws.size());
  for(U i=0;i<l.draws.size();++i) {
    Draw d=l.draws[i];
    if(on[d.group].empty()) continue;
    auto g=state[d.group];
    U alpha=bit_cast<U>(g.alpha*d.alpha);
    auto p=Grammar::colour(l,d.paint,alpha,false);
    if(!p.a) continue;
    auto it=v.slots.try_emplace({d.paint,alpha},U(v.slots.size())).first;
    s.style[i]=it->second; s.ink[i]=p;
    sweep.flatten(l,d,g.m); sweep.finish(i,d.rule);
  }
  struct Slice { int start; Active paints; };
  L splits=0,copied=0,joins=0,updates=0,equality=0,maxCuts=0;
  L emitted=0,edges=0,scatter=0,visits=0,lookup=0;
  // Store only one scanline over time during the sweep; the validation remap
  // checks a one-to-one correspondence of its tokens with the first compiler.
  map<U,U> correspondence;
  for(int y=0;y<h;++y) {
    vector<Row> output(n);
    map<U,Slice> axis{{0,{0,{}}},{n,{0,{}}}};
    auto cut=[&](U t) {
      ++lookup;
      auto it=axis.lower_bound(t);
      if(it->first==t) return it;
      ++splits; copied+=prev(it)->second.paints.size();
      return axis.emplace_hint(it,t,prev(it)->second);
    };
    auto flush=[&](auto it,int x) {
      auto& a=it->second;
      if(a.start==x) return;
      U id=v.classify(s,a.paints);
      for(U t=it->first;t<next(it)->first;++t) {
        output[t].append(x,id); ++emitted;
      }
      a.start=x;
    };
    auto& row=sweep.rows[y];
    sort(row.begin(),row.end(),[](Event a,Event b){return a.x<b.x;});
    edges+=row.size();
    for(auto [x,draw,mask]:row) {
      for(auto [a,b]:on[l.draws[draw].group]) {
        ++visits; scatter+=b-a;
        auto end=cut(b);
        auto first=cut(a);
        for(auto it=first;it!=end;++it) {
          flush(it,x); ++updates;
          if(mask) it->second.paints[draw]=mask;
          else it->second.paints.erase(draw);
        }
        maxCuts=max<L>(maxCuts,axis.size()-1);
        // Internal slices cannot become equal: each had the same previous
        // mask on this draw. Merge neighbors only when open extents agree.
        auto join=[&](auto it){
          if(it==axis.begin() || it->first==n) return;
          auto& left=prev(it)->second;
          if(left.start!=it->second.start) return;
          ++equality;
          if(left.paints==it->second.paints) { ++joins; axis.erase(it); }
        };
        join(first);
        join(end);
      }
    }
    for(auto it=axis.begin();it->first<n;++it) {
      assert(it->second.paints.empty()); flush(it,w);
    }
    for(U t=0;t<n;++t) {
      auto& expected=original.bank.at(original.address.at(t).at(y));
      assert(output[t].end==expected.end);
      for(U i=0;i<expected.end.size();++i) {
        auto [it,inserted]=correspondence.try_emplace(output[t].token[i],expected.token[i]);
        assert(inserted || it->second==expected.token[i]);
      }
    }
  }
  vector<Sums> aa,bb;
  v.evaluate(l,false,&aa); v.evaluate(l,true,&bb);
  assert(aa.size()==base.size() && bb.size()==revision.size() && aa.size()==correspondence.size());
  for(auto [u,i]:correspondence) assert(aa.at(u)==base.at(i) && bb.at(u)==revision.at(i));
  assert(scatter==original.c.events && emitted==original.c.pieces);
  cout<<"volume groupReads="<<checked<<" periods="<<ranges<<" segments="<<v.c.segments
      <<" crossings="<<v.c.crossings<<" changes="<<edges<<" frameScatter="<<scatter
      <<" visits="<<visits<<" searches="<<lookup<<" splits="<<splits<<" copied="<<copied
      <<" joins="<<joins<<" equality="<<equality<<" peakBands="<<maxCuts
      <<" updates="<<updates<<" rectangles="<<v.c.pieces<<" emitted="<<emitted
      <<" splitTests="<<v.c.splitTests<<" links="<<v.c.links<<" terms="<<v.c.weights<<endl;
}
