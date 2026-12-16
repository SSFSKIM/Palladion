// Included only by cursor.cpp. The common frame/row consumers remain unchanged.
struct Verb {
  float y;
  U draw,a,b; // b's high bit signals CUBIC with control sequence b,b+1,b+2
};
struct Cursor {
  U group,index=0;
  int next=0;
  Matrix m;
};
struct Batch {
  vector<Cursor> readers;
  map<U,vector<LineTest>> active;
};
struct Queue {
  vector<vector<Verb>> group;
  array<Batch,8> batch;
  L read=0,prepared=0,verbs=0,checks=0,rebuild=0,fronts=0,capacity=0;
  L pool=0,peakCap=0,peakOneCap=0,peakCombined=0,starts=0,cursorB=0;
  L sorts=0,controlReads=0,skipped=0,admitted=0,moved=0,skippedCursor=0;
  void reset(const List& l,U d) {
    auto draw=l.draws.at(d); auto path=l.paths.at(draw.path);
    auto& v=group[draw.group];
    auto lower=[&](U index){ ++controlReads; return draw.local(l.points.at(index)).y; };
    auto line=[&](U a,U b) {
      if(a!=b) v.push_back({min(lower(a),lower(b)),d,a,b});
    };
    U pos=path.p,start=0,prior=0; bool open=false;
    assert(pos+path.count<(1u<<31));
    for(U i=path.v;i<path.v+path.n;++i) {
      ++read;
      U verb=l.verbs.at(i);
      if(verb==0 || verb==4) {
        if(open) line(prior,start);
        if(verb==0) start=pos++;
        prior=start;
        open=verb==0;
      } else if(verb==1) {
        line(prior,pos); prior=pos++; open=true;
      } else {
        // This input contains no quadratic curves. Do not infer a lower
        // bound through rounded degree elevation without a separate proof.
        assert(verb==3);
        float lo=min({lower(prior),lower(pos),lower(pos+1),lower(pos+2)});
        v.push_back({lo,d,prior,pos|0x80000000u});
        prior=pos+2; pos+=3; open=true;
      }
    }
    if(open) line(prior,start);
    assert(pos==path.p+path.count);
  }
  static int firstRow(float y,Matrix m,int h) {
    assert(m.b==0 && m.d>0 && isfinite(m.d));
    float v=(m.d*y+m.f)*h/1080.f;
    return clamp(down(lround(v*1024),1024),0,h);
  }
  void init(const List& l,U first,int h,vector<Front>& frames,Charge& c) {
    group.resize(l.h.ng);
    vector<bool> needed(l.draws.size());
    // Skip inactive-for-all source nodes before spending any preparation.
    for(U j=0;j<8;++j) {
      auto& f=frames.emplace_back(h);
      f.palette.resize(l.draws.size()); c.tableB+=16*l.draws.size();
      for(U d=0;d<l.draws.size();++d) {
        auto draw=l.draws[d]; auto g=l.groups.at((first+j)*l.h.ng+draw.group);
        auto p=paint(l.inks[draw.paint].rgba,draw.alpha*g.alpha,false);
        f.palette[d]=rgba(p);
        if(p.a) { needed[d]=true; ++c.boxes; }
      }
    }
    for(U d=0;d<l.draws.size();++d) if(needed[d]) { ++prepared; reset(l,d); }
    for(U g=0;g<group.size();++g) {
      auto& v=group[g];
      if(v.empty()) continue;
      sort(v.begin(),v.end(),[&](auto& a,auto& b){++sorts; return a.y<b.y;});
      verbs+=v.size(); capacity+=v.capacity()*sizeof(Verb);
      for(U j=0;j<8;++j) {
        auto step=l.groups.at((first+j)*l.h.ng+g);
        if(step.alpha==0) continue;
        batch[j].readers.push_back({g,0,firstRow(v[0].y,step.m,h),step.m});
        cursorB+=sizeof(Cursor);
      }
    }
    c.wakeB=verbs*sizeof(Verb)+cursorB+4*(group.size()+1);
  }
  void advance(const List& l,U j,int y,Front& f,SweepTrial& machine,Sweep& s,
               vector<Event>& events,vector<Record>& emitted,Charge& c) {
    auto& b=batch[j];
    for(auto& cursor:b.readers) {
      ++checks;
      if(cursor.next!=y) { ++skippedCursor; continue; }
      const auto& v=group[cursor.group];
      auto m=cursor.m;
      while(cursor.next==y) {
        auto verb=v.at(cursor.index++);
        cursor.next=cursor.index==v.size()?s.h:firstRow(v[cursor.index].y,m,s.h);
        assert(cursor.next>=y);
        ++starts;
        if(!f.palette[verb.draw][3]) continue;
        auto local=l.draws[verb.draw].local;
        auto load=[&](U id) {
          ++rebuild;
          P p=m(local(l.points.at(id)));
          return P{p.x*s.w/l.h.w,p.y*s.h/l.h.h};
        };
        auto& lines=*s.capture;
        lines.clear();
        if(verb.b>>31) {
          U i=verb.b&0x7fffffff;
          P a=load(verb.a),u=load(i),w=load(i+1),p=load(i+2);
          s.cubic(a,u,w,p);
        } else s.line(load(verb.a),load(verb.b));
        c.peakPath=max<L>(c.peakPath,lines.size());
        for(auto l:lines) {
          int a=min(l.a.y,l.b.y),z=max(l.a.y,l.b.y);
          if(a==z || z<=0 || a>=1024*s.h) { ++skipped; continue; }
          assert(max(0,down(a,1024))>=y);
          auto& live=b.active[verb.draw];
          if(live.empty()) ++c.open;
          L old=live.capacity();
          live.emplace_back(l,machine.testOnly,false);
          if(live.capacity()!=old) moved+=old;
          pool+=(live.capacity()-old)*sizeof(LineTest);
          ++c.edges; c.resident+=sizeof(LineTest);
        }
        peakCap=max(peakCap,pool);
        peakCombined=max(peakCombined,pool+c.work+lines.size()*sizeof(Line));
        c.account(lines.size()*sizeof(Line));
      }
    }
    L now=0,cur=0,live=0;
    for(auto it=b.active.begin();it!=b.active.end();) {
      U d=it->first; auto& edges=it->second;
      now+=edges.size()*sizeof(LineTest); cur+=edges.capacity()*sizeof(LineTest);
      ++fronts;
      machine.compiled.reset(edges.size(),l.draws[d].rule);
      for(auto& e:edges) {
        ++admitted;
        if(e.a.y>=(y+1)*1024) continue;
        ++live;
        machine.transfer(e,e.cell<8>(),y);
      }
      emitted.clear();
      machine.compiled.emit(emitted);
      for(auto [x,mask]:emitted) events.push_back({x,d,mask});
      auto end=erase_if(edges,[&](auto& e){return y+1==s.h || e.b.y<=(y+1)*1024;});
      c.resident-=end*sizeof(LineTest);
      if(edges.empty()) {
        pool-=edges.capacity()*sizeof(LineTest);
        --c.open; it=b.active.erase(it);
      } else ++it;
    }
    peakCombined=max(peakCombined,pool+c.work+events.size()*sizeof(Event));
    c.peakLive=max(c.peakLive,live); c.oneStepPeak=max(c.oneStepPeak,now);
    peakOneCap=max(peakOneCap,cur);
  }
  void report() const {
    assert(!pool);
    cout<<"cursor prepared="<<prepared<<" sourceVerbs="<<read<<" localReads="<<controlReads
        <<" queue="<<verbs<<" sortComparisons="<<sorts<<" capacityB="<<capacity
        <<" cursorB="<<cursorB<<" checks="<<checks<<" skippedCursor="<<skippedCursor
        <<" started="<<starts<<" controlReads="<<rebuild<<" ignoredEdges="<<skipped<<endl;
    cout<<"residentEdgeVisits="<<admitted<<" activeDrawRows="<<fronts
        <<" edgeCapacityB="<<peakCap<<" singleCapacityB="<<peakOneCap
        <<" edgeMovesAtGrowth="<<moved<<" peakWithBuffersB="<<peakCombined<<endl;
  }
};
