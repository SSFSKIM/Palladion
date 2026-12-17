// Inserted in pick.cpp. Units: word counts except CPU scratch (bytes).
// Model the single main-queue submission including a same-submit gather
// and one full copy of its private output to a readback destination.
static bool compact(Q count,Q queries) {
  return count<=maxIndex && queries<=65535ull*128 && queries<=maxIndex;
}

struct Gap {
  Q end,next;
  Q saved() const { return next-end; }
};

static Words read(const Slot& f,const List& p,Arm arm,U cap,Buffer& b,Stats& s,
                  Fault fault=None,U penalty=0,bool trim=false) {
  s=Stats{}; // readback allocation persists, not the command list or destination cursor
  if (!f.entity) throw std::invalid_argument("requires IDs");
  bool asc=true,desc=true;
  const Q n=p.size(), count=f.ids.size();
  for (Q i=0;i<n;++i) {
    ++s.valid;
    if (p[i]>=count) throw std::out_of_range("pixel");
    if (i && (arm==Spans || arm==Unique)) {
      asc &= p[i]>=p[i-1];
      desc &= p[i]<=p[i-1];
    }
  }
  if (!n) return {};
  if ((arm>=Direct && !compact(count,n)) ||
      ((arm==Spans || arm==Unique) && n>maxIndex))
    throw Failure{Refusal::Domain};
  bool sparse=arm==Stock && n<=cap && n<count;
  bool ordered=arm==Spans || arm==Unique;
  Words order;
  if (ordered && !asc && !desc) {
    order.resize(n);
    std::iota(order.begin(),order.end(),0u);
    std::sort(order.begin(),order.end(),[&](U i,U j) {
      ++s.cmp;
      return p[i]<p[j];
    });
  }
  auto ordinal=[&](Q i)->Q {
    return order.empty() ? (asc ? i : n-i-1) : order[i];
  };
  auto pixel=[&](Q i) { ++s.visits; return p[ordinal(i)]; };
  std::vector<Gap> cuts;
  Words upload;
  Q total=sparse?n:count;
  if (arm==Spans) {
    // The cap includes the first span. Heap root is the cheapest kept
    // break. A penalty (in words) is hypothetical, not calibrated.
    cuts.reserve(std::min<Q>(n-1,cap-1));
    auto less=[&](Gap a,Gap d) {
      ++s.gapcmp;
      return a.saved()>d.saved();
    };
    Q last=pixel(0);
    total=pixel(n-1)-last+1;
    for (Q i=1;i<n;i++) {
      Q x=pixel(i);
      if (x==last) continue;
      Gap g{last+1,x};
      last=x;
      if (g.saved()<=penalty || cap==1) continue;
      if (cuts.size()==cap-1) {
        ++s.gapcmp;
        if (g.saved()<=cuts.front().saved()) continue;
        std::pop_heap(cuts.begin(),cuts.end(),less);
        cuts.pop_back();
      }
      ++s.cuts;
      cuts.push_back(g);
      std::push_heap(cuts.begin(),cuts.end(),less);
    }
    std::sort(cuts.begin(),cuts.end(),[&](Gap a,Gap d) {
      ++s.gapcmp;
      return a.end<d.end;
    });
    for (Gap g:cuts) total-=g.saved();
  } else if (arm==Unique || arm==Direct) {
    upload.reserve(n+1);
    upload.push_back(0);
    for (Q i=0;i<n;i++) {
      U x=U(pixel(i));
      if (i==0 || arm==Direct || x!=upload.back()) upload.push_back(x);
    }
    total=upload.size()-1;
    upload[0]=U(total);
  } else if (arm==Grid) {
    // Infer a rectangular or strided stream *in caller order*. Prove
    // every generated address before committing. All arithmetic below
    // is modulo 2^32, also for a negative horizontal/vertical step.
    total=n;
    U first=U(p[0]), dx=n>1?U(p[1])-first:0;
    U width=1;
    while (width<n) {
      ++s.visits;
      if (U(p[width])-U(p[width-1])!=dx) break;
      ++width;
    }
    U dy=width<n?U(p[width])-first:0;
    for (U i=0;i<n;++i) {
      ++s.visits;
      if (first+(i%width)*dx+(i/width)*dy!=p[i]) throw Failure{Refusal::Domain};
    }
    upload={U(n),first,dx,width,dy};
  }
  s.scratch=sizeof(U)*(order.capacity()+upload.capacity())+sizeof(Gap)*cuts.capacity();
  s.up=upload.size();
  Q required=sparse?cap:total;
  if (b.bytes.size()<required || (trim && b.bytes.size()>2*required)) {
    b.bytes=Words(required);
    b.stale=false;
    ++s.alloc;
  }
  // Neither backend recognizes a union of partial copies as a whole.
  bool whole=(arm==Spans?cuts.empty():!sparse) && total==b.bytes.size();
  if (!whole && fault!=OmitClear) {
    s.clear=b.bytes.size();
    std::fill(b.bytes.begin(),b.bytes.end(),0);
    whole=true;
  }
  Q cursor=0;
  auto copy=[&](const Words& src,Q begin,Q len) {
    assert(len && begin+len<=src.size() && cursor+len<=b.bytes.size());
    std::copy_n(src.data()+begin,len,b.bytes.data()+cursor);
    cursor+=len;
    ++s.commands;
  };
  if (arm==Spans) {
    Q left=pixel(0);
    for (Gap g:cuts) {
      copy(f.ids,left,g.end-left);
      left=g.next;
    }
    copy(f.ids,left,pixel(n-1)+1-left);
  } else if (arm>=Direct) {
    s.groups=U((total+127)/128);
    Words device(total);
    for (U i=0;i<upload[0];i++) {
      U x=arm==Grid?upload[1]+(i%upload[3])*upload[2]+(i/upload[3])*upload[4]:upload[i+1];
      device[i]=f.ids.at(x);
      ++s.loads;
    }
    copy(device,0,total);
  } else if (sparse) {
    for (Q x:p) copy(f.ids,x,1);
  } else copy(f.ids,0,count);
  assert(cursor==total);
  s.copy=cursor;
  // Prior to wait these counters are the recorded/requested work,
  // not evidence it executed. A refused upload spends this submission.
  ++s.submits;
  ++s.waits;
  if (fault==Submission || (fault==Upload && s.up)) {
    b.stale=true;
    throw Failure{Refusal::Nested};
  }
  if (whole) b.stale=false;
  if (f.failed>f.made && f.failed<=f.last) throw Failure{Refusal::Window};
  ++s.maps;
  s.map=b.bytes.size();
  if (b.stale || fault==Map) throw Failure{Refusal::Mapping};
  Words result(n);
  if (ordered) {
    Q offset=0,rank=0,prev=pixel(0);
    size_t j=0;
    for (Q i=0;i<n;i++) {
      Q x=pixel(i);
      if (arm==Unique) rank+=x!=prev;
      else {
        if (j<cuts.size() && x>=cuts[j].next) offset+=cuts[j++].saved();
        rank=x-prev-offset; // prev is span hull start for Spans
      }
      result[ordinal(i)]=b.bytes.at(rank);
      if (arm==Unique) prev=x;
      ++s.scatter;
    }
  } else {
    for (Q i=0;i<n;i++) result[i]=b.bytes.at(sparse || arm>=Direct?i:p[i]);
  }
  return result;
}
