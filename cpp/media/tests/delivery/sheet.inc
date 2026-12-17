// Private single-IDAT transposition experiment. Input arrives cell-major;
// each scanline receives its spans left to right even when file offsets jump.
namespace {
constexpr int block=65535;

struct Writer {
  int fd;
  Cost& cost;
  Fault fault;
  std::array<Byte,65536> buf;
  int base=0, used=0;

  Writer(int f, Cost& c, Fault t):fd(f),cost(c),fault(t) {}
  void flush() {
    for (int off=0;off<used;) {
      int n=used-off;
      if (fault==Fault::short_io) n=std::min(n,503);
      if (fault==Fault::write && cost.wrote>=65536) throw Failed{};
      auto k=pwrite(fd,buf.data()+off,n,base+off);
      ++cost.writes;
      if (k<0 && errno==EINTR) continue;
      need(k>0);
      cost.wrote+=int(k);
      off+=int(k);
    }
    base+=used;
    used=0;
  }
  void put(int at,const Byte* p,int n) {
    if (at!=base+used) {
      ++cost.jumps;
      flush();
      base=at;
    }
    while (n) {
      int k=std::min(n,int(buf.size())-used);
      std::memcpy(buf.data()+used,p,k);
      p+=k;
      n-=k;
      used+=k;
      if (used==int(buf.size())) flush();
    }
  }
};

static void be(Byte* dst,unsigned v) {
  for (int i=0;i<4;i++) dst[i]=Byte(v>>(24-8*i));
}

struct Line {
  unsigned ad=1, crc=0;
  int raw=0, wire=0;
};

class Image {
  Grid g;
  Writer& out;
  int y=0;
  unsigned ad=1, crc=0;
  int size;
 public:
  Image(Grid grid,Writer& w):g(grid),out(w),size(6+g.raw()+5*((g.raw()+block-1)/block)) {
    Byte head[43]={137,80,78,71,13,10,26,10,0,0,0,13,'I','H','D','R'};
    be(head+16,g.w());
    be(head+20,g.h());
    head[24]=8;
    head[25]=2;
    be(head+29,crc32(0,head+12,17));
    be(head+33,size);
    std::memcpy(head+37,"IDAT\x78\x01",6);
    crc=crc32(0,head+37,6);
    out.put(0,head,sizeof head);
  }

  void append(Line& s,int dy,const Byte* p,int n) {
    int pos=(y+dy)*g.stride()+s.raw;
    need(s.raw+n<=g.stride() && pos+n<=g.raw());
    s.raw+=n;
    s.ad=adler32(s.ad,p,n);
    while (n) {
      // A block header belongs to the span containing its first raw byte.
      int at=43+pos+5*(pos/block);
      if (!(pos%block)) {
        int k=std::min(block,g.raw()-pos);
        unsigned neg=65535-k;
        Byte h[]={Byte(pos+k==g.raw()),Byte(k),Byte(k>>8),Byte(neg),Byte(neg>>8)};
        out.put(at,h,5);
        s.crc=crc32(s.crc,h,5);
        s.wire+=5;
      }
      int k=std::min(n,block-pos%block);
      out.put(at+5,p,k);
      s.crc=crc32(s.crc,p,k);
      s.wire+=k;
      pos+=k;
      p+=k;
      n-=k;
    }
  }

  void fold(const Line& s) {
    need(s.raw==g.stride());
    ad=adler32_combine(ad,s.ad,s.raw);
    crc=crc32_combine(crc,s.crc,s.wire);
    ++y;
  }

  void end() {
    need(y==g.h());
    Byte tail[20]={0,0,0,0,0,0,0,0,0,0,0,0,'I','E','N','D',174,66,96,130};
    be(tail,ad);
    be(tail+4,crc32(crc,tail,4));
    out.put(41+size-4,tail,20);
    out.flush();
    need(out.cost.wrote==57+size);
  }
};

static void old_row(int fd,int pos,Byte* p,int n,Cost& cost) {
  while (n) {
    int k=std::min(n,block-pos%block);
    auto got=pread(fd,p,k,48+pos+5*(pos/block));
    ++cost.reads;
    if (got<0 && errno==EINTR) continue;
    need(got>0);
    cost.read+=int(got);
    p+=got;
    n-=int(got);
    pos+=int(got);
  }
}

// With <=1 fresh cell in a band, the callback can drive entire output
// rows. The other cells are pull sources. One 64 KiB window only when
// all donors are densely clustered in a single old band; otherwise use
// the exact-range reader (a permutation needn't preserve that locality).
static Book pull(Writer& out,Grid g,const Plan& ids,const Plan& from,int old,const Book& book) {
  Cost& c=out.cost;
  Image png(g,out);
  Book next(g.n);
  Bytes line(g.stride()), window(65536);
  using SHA=std::unique_ptr<AVSHA,decltype(&av_free)>;
  std::vector<SHA> hashes;
  hashes.reserve(g.cols);
  for (int i=0;i<g.cols;i++) {
    hashes.emplace_back(av_sha_alloc(),av_free);
    need(hashes.back()!=nullptr);
  }
  c.scratch=out.buf.size()+line.size()+window.size()+next.size()*sizeof(Digest)+
            hashes.size()*(sizeof(SHA)+av_sha_size);
  auto pos=[&](int src,int r) {
    return (4+src/g.cols*(g.ch+4)+r)*g.stride()+13+3*(src%g.cols)*(g.cw+4);
  };
  auto at=[](int p) { return 48+p+5*(p/block); };
  for (int a=0;;a+=g.cols) {
    auto emit=[&] {
      Line s;
      png.append(s,0,line.data(),g.stride());
      png.fold(s);
    };
    std::fill(line.begin(),line.end(),48);
    line[0]=0;
    for (int y=0;y<4;y++) emit();
    if (a>=g.n) break;
    int end=std::min(g.n,a+g.cols);
    int lo=int(book.size()),hi=-1,fresh=0;
    for (int k=a;k<end;k++) {
      auto h=hashes[k-a].get();
      need(av_sha_init(h,256)==0);
      av_sha_update(h,reinterpret_cast<const Byte*>(&ids[k]),sizeof(int));
      if (from[k]<0) { ++fresh; continue; }
      need(old>=0 && from[k]<int(book.size()));
      lo=std::min(lo,from[k]);
      hi=std::max(hi,from[k]);
    }
    need(fresh<=1);
    bool dense=hi>=0 && lo/g.cols==hi/g.cols && (end-a-fresh)*2>=g.cols;
    int begin=0,limit=0,last=0;
    for (int r=0;r<g.ch;r++) {
      if (dense && r==last) {
        begin=at(pos(lo,r));
        auto stop=[&](int past) { return at(pos(hi,past-1)+3*g.cw-1)+1; };
        while (last<g.ch && stop(last+1)-begin<=int(window.size())) ++last;
        need(last>r);
        limit=stop(last);
        for (int off=begin;off<limit;) {
          auto n=pread(old,window.data()+(off-begin),limit-off,off);
          ++c.reads;
          if (n<0 && errno==EINTR) continue;
          need(n>0);
          c.read+=int(n);
          off+=int(n);
        }
      }
      for (int k=a;k<end;k++) {
        Byte* dst=line.data()+13+3*(k-a)*(4+g.cw);
        int src=from[k], n=3*g.cw;
        if (src<0) {
          row(dst,ids[k],r,g.cw);
          c.fresh+=n;
        } else if (!dense) {
          old_row(old,pos(src,r),dst,n,c);
        } else {
          for (int p=pos(src,r);n;) {
            int len=std::min(n,block-p%block);
            need(at(p)>=begin && at(p)+len<=limit);
            std::memcpy(dst,window.data()+(at(p)-begin),len);
            dst+=len;
            n-=len;
            p+=len;
          }
          dst-=3*g.cw;
        }
        av_sha_update(hashes[k-a].get(),dst,3*g.cw);
        c.hashed+=3*g.cw;
      }
      emit();
    }
    for (int k=a;k<end;k++) {
      av_sha_final(hashes[k-a].get(),next[k].data());
      if (from[k]>=0) need(next[k]==book[from[k]]);
    }
  }
  png.end();
  return next;
}

static Book assemble(Writer& out,Grid g,int budget,const Plan& ids,const Plan& from,
                     int old,const Book& book) {
  if (budget<0) return pull(out,g,ids,from,old,book);
  Cost& c=out.cost;
  Image png(g,out);
  std::unique_ptr<AVSHA,decltype(&av_free)> hash(av_sha_alloc(),av_free);
  need(hash!=nullptr);
  int cell=3*g.cw*g.ch;
  // Hold at most K complete earlier cells. The last cell in each bundle
  // drives the output, so a one-column sheet needs no held RGB at all.
  int held=std::min({g.cols-1,budget/cell,g.n-1});
  Bytes stage(held*cell), line(g.stride());
  std::vector<Line> states(g.ch);
  Book next(g.n);
  c.scratch=stage.size()+line.size()+states.size()*sizeof(Line)+out.buf.size()+
            next.size()*sizeof(Digest)+av_sha_size;
  for (int start=0;;start+=g.cols) {
    std::fill(line.begin(),line.end(),48);
    line[0]=0;
    for (int r=0;r<4;r++) {
      Line gap;
      png.append(gap,0,line.data(),g.stride());
      png.fold(gap);
    }
    if (start>=g.n) break;
    std::fill(states.begin(),states.end(),Line{});
    int end=std::min(start+g.cols,g.n);
    for (int a=start;a<end;a+=held+1) {
      int last=std::min(a+held,end-1);
      int left=a==start?0:1+3*(a-start)*(4+g.cw);
      int right=last+1==end?g.stride():1+3*(last+1-start)*(4+g.cw);
      for (int k=a;k<=last;k++) {
        need(av_sha_init(hash.get(),256)==0);
        av_sha_update(hash.get(),reinterpret_cast<const Byte*>(&ids[k]),sizeof(int));
        const int src=from[k];
        if (src>=0) need(old>=0 && src<int(book.size()));
        for (int r=0;r<g.ch;r++) {
          Byte* dst;
          if (k==last) {
            std::fill(line.begin()+left,line.begin()+right,48);
            if (left==0) line[0]=0;
            dst=line.data()+13+3*(k-start)*(4+g.cw);
            for (int j=a;j<k;j++)
              std::memcpy(line.data()+13+3*(j-start)*(4+g.cw),
                          stage.data()+(j-a)*cell+r*3*g.cw,3*g.cw);
          } else {
            dst=stage.data()+(k-a)*cell+r*3*g.cw;
            c.staged+=3*g.cw;
          }
          if (src<0) {
            row(dst,ids[k],r,g.cw);
            c.fresh+=3*g.cw;
          } else {
            int x=4+src%g.cols*(4+g.cw), y=4+src/g.cols*(4+g.ch)+r;
            old_row(old,y*g.stride()+1+3*x,dst,3*g.cw,c);
          }
          av_sha_update(hash.get(),dst,3*g.cw);
          c.hashed+=3*g.cw;
          if (k==last) png.append(states[r],r,line.data()+left,right-left);
        }
        av_sha_final(hash.get(),next[k].data());
        if (src>=0) need(next[k]==book[src]);
      }
    }
    for (const auto& s:states) png.fold(s);
  }
  png.end();
  return next;
}

// Same directory, single publisher. Old sidecar removed only *after* the
// candidate is complete and accepted. A rename failure can still orphan
// the old PNG and a later metadata failure can orphan the new one.
static Book deliver(Grid g,int budget,const Plan& ids,const Plan& from,
                    const Book& book,Cost& cost,Fault fault) {
  int old=-1;
  int fd=open("tmp",O_WRONLY|O_CREAT|O_EXCL,0600);
  need(fd>=0);
  bool meta=false;
  try {
    if (!book.empty()) {
      old=open("old",O_RDONLY);
      need(old>=0);
    }
    Writer out(fd,cost,fault);
    auto next=assemble(out,g,budget,ids,from,old,book);
    if (old>=0) {
      int rc=close(old);
      old=-1;
      need(!rc);
    }
    int rc=close(fd);
    fd=-1;
    need(!rc && fault!=Fault::close && fault!=Fault::backend);
    fd=open("meta.tmp",O_WRONLY|O_CREAT|O_EXCL,0600);
    need(fd>=0);
    meta=true;
    need(write(fd,"N",1)==1);
    rc=close(fd);
    fd=-1;
    need(!rc);
    need(unlink("meta")==0 || errno==ENOENT);
    need(fault!=Fault::rename && rename("tmp","out")==0);
    need(fault!=Fault::sidecar && rename("meta.tmp","meta")==0);
    return next;
  } catch (...) {
    if (old>=0) close(old);
    if (fd>=0) close(fd);
    unlink("tmp");
    if (meta) unlink("meta.tmp");
    throw;
  }
}
} // namespace
