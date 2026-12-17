// Count bytes at real read/write boundaries in a serial interleaving.
// A suspended write is represented by inspecting the owners at that call.
struct Cost {
  size_t chunk=0,live=0,cpu=0,copied=0,onDisk=0,onDiskCPU=0,atTail=0,atTailCPU=0;
  size_t png=0,cache=0,old=0,extra=0,cctx=0,hashed=0,input=0,decoded=0,dctx=0;
  int reads=0;
  bool disk=false,tail=false,warned=false,checked=false,firstWasFinal=false;
  void pause() {
    if (disk) return;
    disk=true;
    onDisk=live;
    onDiskCPU=cpu;
  }
};
struct Owned {
  Bytes v;
  size_t& charge;
  Owned(size_t n,size_t& counter,Data src):v(n),charge(counter) {
    assert(!charge && n>=src.size());
    charge=n;
    std::copy(src.begin(),src.end(),v.begin());
  }
  ~Owned() { charge=0; }
  Owned(const Owned&)=delete;
};
struct Reject {};
static void require(bool ok) { if (!ok) throw Reject{}; }
static void zcheck(size_t z) { require(!ZSTD_isError(z)); }
static void be(unsigned char* p,unsigned x) {
  for (int i=0;i<4;i++) p[i]=x>>(24-i*8);
}
static void le(unsigned char* p,uint64_t x,int n) {
  for (int i=0;i<n;i++) p[i]=x>>(8*i);
}
static void fix_check(Bytes& h) {
  auto sum=blake3(Data(h).first(112));
  std::copy_n(sum.bytes.begin(),16,h.begin()+112);
}
static void finish_header(Bytes& h,size_t size) {
  le(h.data()+104,size,8);
  fix_check(h);
}
static Bytes header(Frame f,Hash digest,size_t size) {
  Bytes h(128);
  std::memcpy(h.data(),"PLDFRAME",8);
  h[8]=h[12]=h[24]=1;
  le(&h[16],f.w,4);
  le(&h[20],f.h,4);
  std::memcpy(&h[32],f.key.bytes.data(),32);
  std::memcpy(&h[64],digest.bytes.data(),32);
  le(&h[96],f.size(),8);
  finish_header(h,size);
  return h;
}
struct Digest {
  blake3_hasher state;
  Digest() { blake3_hasher_init(&state); }
  void add(Data s) { blake3_hasher_update(&state,s.data(),s.size()); }
  Hash get() const {
    Hash h;
    blake3_hasher_finalize(&state,h.bytes.data(),32);
    return h;
  }
};

struct Temp {
  const char* path;
  int fd;
  size_t& bytes;
  Temp(const char* p,size_t& c):path(p),fd(open(p,O_RDWR|O_CREAT|O_EXCL,0600)),bytes(c) { assert(fd>=0); }
  Temp(const Temp&)=delete;
  ~Temp() {
    if (fd>=0) close(fd);
    if (path) unlink(path);
  }
  void put(Data b,size_t pos) {
    while (!b.empty()) {
      auto k=pwrite(fd,b.data(),b.size(),pos);
      if (k<0 && errno==EINTR) continue;
      require(k>0);
      bytes+=k;
      pos+=k;
      b=b.subspan(k);
    }
  }
  void seal() {
    int was=fd;
    fd=-1;
    require(close(was)==0);
  }
  void publish(const char* dst) {
    assert(fd<0);
    require(rename(path,dst)==0);
    path=nullptr;
  }
};
static void fetch(int fd,std::span<unsigned char> dst,size_t& pos,size_t& count) {
  while (!dst.empty()) {
    auto n=pread(fd,dst.data(),dst.size(),pos);
    if (n<0 && errno==EINTR) continue;
    require(n>0);
    pos+=n;
    count+=n;
    dst=dst.subspan(n);
  }
}

class Png {
  Temp& tmp;
  const size_t row;
  size_t left,used=0,x=0;
  unsigned crc,ad=1;
  Bytes b=Bytes(5+65535);
  Digest* seal;
  void put(Data s) {
    tmp.put(s,tmp.bytes);
    if (seal) seal->add(s);
  }
  void span(Data data) {
    while (!data.empty()) {
      size_t n=std::min(data.size(),65535-used);
      require(n<=left);
      std::memcpy(&b[5+used],data.data(),n);
      used+=n;
      left-=n;
      data=data.subspan(n);
      if (!left || used==65535) {
        b[0]=!left;
        le(&b[1],used,2);
        le(&b[3],65535-used,2);
        ad=adler32(ad,&b[5],used);
        crc=crc32(crc,b.data(),used+5);
        put(Data(b).first(5+used));
        used=0;
      }
    }
  }
 public:
  Png(Frame f,Temp& t,Digest* proof=nullptr):tmp(t),row(4*f.w),left(f.size()+f.h),seal(proof) {
    unsigned char h[43]={137,80,78,71,13,10,26,10,0,0,0,13,'I','H','D','R'};
    be(h+16,f.w); be(h+20,f.h);
    h[24]=8; h[25]=6;
    be(h+29,crc32(0,h+12,17));
    be(h+33,6+left+5*((left+65534)/65535));
    std::memcpy(h+37,"IDAT\x78\x01",6);
    crc=crc32(0,h+37,6);
    put(h);
  }
  void append(Data data) {
    const unsigned char filter=0;
    while (!data.empty()) {
      if (!x) span({&filter,1});
      auto n=std::min(data.size(),row-x);
      span(data.first(n));
      x=(x+n)%row;
      data=data.subspan(n);
    }
  }
  void end() {
    require(!left && !used && !x);
    unsigned char tail[20]={0,0,0,0,0,0,0,0,0,0,0,0,'I','E','N','D',174,66,96,130};
    be(tail,ad);
    be(tail+4,crc32(crc,tail,4));
    put(tail);
  }
};

// A still-private stored PNG, not an arbitrary PNG parser. Sizes from
// the producer, never the file. Check the exact wire stream before use.
template<class Fn>
static void replay(Temp& tmp,Frame f,Hash expected,Cost& c,Fn feed) {
  Bytes buf(65540);
  size_t pos=0,r=0;
  Digest proof;
  ++c.reads;
  auto read=[&](size_t n) {
    auto block=std::span(buf).first(n);
    fetch(tmp.fd,block,pos,c.old);
    proof.add(block);
    c.hashed+=n;
  };
  read(43);
  while (r<f.size()+f.h) {
    size_t n=std::min<size_t>(65535,f.size()+f.h-r);
    read(n+5);
    size_t take=0;
    for (size_t i=0;i<n;) {
      const size_t stride=4*f.w+1;
      if (r%stride==0) { ++i; ++r; continue; }
      size_t m=std::min(n-i,stride-r%stride);
      std::memmove(buf.data()+take,buf.data()+5+i,m);
      take+=m; r+=m; i+=m;
    }
    if (take) feed(Data(buf).first(take));
  }
  read(20);
  struct stat st{};
  require(fstat(tmp.fd,&st)==0 && st.st_size==off_t(pos) && proof.get()==expected);
}

class Store {
  Frame f;
  Temp& out;
  Cost& c;
  Fault fault;
  Digest digest;
  size_t consumed=0;
  std::unique_ptr<ZSTD_CCtx,decltype(&ZSTD_freeCCtx)> ctx{ZSTD_createCCtx(),ZSTD_freeCCtx};
  Bytes buf;
  bool stream;
 public:
  Store(Frame frame,Temp& t,Cost& cost,Fault failure,bool bounded):
      f(frame),out(t),c(cost),fault(failure),buf(bounded?step:ZSTD_compressBound(f.size())),stream(bounded) {
    require(ctx!=nullptr);
    zcheck(ZSTD_CCtx_setParameter(ctx.get(),ZSTD_c_compressionLevel,3));
    zcheck(ZSTD_CCtx_setParameter(ctx.get(),ZSTD_c_checksumFlag,1));
    zcheck(ZSTD_CCtx_setParameter(ctx.get(),ZSTD_c_contentSizeFlag,1));
    zcheck(ZSTD_CCtx_setPledgedSrcSize(ctx.get(),f.size()));
  }
  void body(size_t n) {
    if (!n) return;
    c.cctx=std::max(c.cctx,ZSTD_sizeof_CCtx(ctx.get()));
    c.pause();
    if (fault==CacheIO) {
      out.put(Data(buf).first(n/2),128);
      c.warned=true;
      return;
    }
    out.put(Data(buf).first(n),128+out.bytes);
  }
  void append(Data part,std::shared_ptr<Owned>* done=nullptr) {
    if (c.warned) return;
    consumed+=part.size();
    require(consumed<=f.size());
    digest.add(part);
    c.hashed+=part.size();
    if (!stream) {
      require(part.size()==f.size());
      auto n=ZSTD_compress2(ctx.get(),buf.data(),buf.size(),part.data(),part.size());
      zcheck(n);
      if (done) done->reset(); // digest and compression no longer need the source
      body(n);
      return;
    }
    bool last=consumed==f.size();
    // Stable: one immutable span, same address, size and position
    // across all output drains until zstd acknowledges the frame end.
    if (done) {
      require(part.size()==f.size());
      zcheck(ZSTD_CCtx_setParameter(ctx.get(),ZSTD_c_stableInBuffer,1));
    }
    ZSTD_inBuffer in{part.data(),part.size(),0};
    do {
      ZSTD_outBuffer dest{buf.data(),buf.size(),0};
      auto n=ZSTD_compressStream2(ctx.get(),&dest,&in,last?ZSTD_e_end:ZSTD_e_continue);
      zcheck(n);
      if (done && n==0 && in.pos==in.size) {
        c.firstWasFinal=!c.disk;
        done->reset();
      }
      body(dest.pos);
      if (c.warned || (in.pos==in.size && (!last || !n))) break;
    } while (true);
  }
  void end() {
    if (c.warned) return;
    require(consumed==f.size() && out.bytes<=ZSTD_compressBound(f.size()));
    out.put(header(f,digest.get(),out.bytes),0);
    out.seal();
  }
};

static void candidate(const Truth& t,Path route,bool late,Fault fault,Cost& c) {
  auto f=t.f;
  size_t raw=f.size();
  // Explicit stress assumption: 2 MiB granules plus one sibling granule.
  size_t gran=2u<<20;
  c.chunk=((raw+gran-1)/gran+1)*gran;
  auto src=std::make_shared<Owned>(c.chunk,c.live,t.pixels);
  if (route==Detached) {
    src=std::make_shared<Owned>(raw,c.cpu,Data(src->v).first(raw));
    c.copied=raw;
  }
  auto second=late && route!=Replay?src:std::shared_ptr<Owned>{};
  auto writer=route==Shared || route==Detached || route==Early || route==Stable?src:std::shared_ptr<Owned>{};
  Temp png("p.tmp",c.png),cache("z.tmp",c.cache);
  Digest seal;
  {
    Png encoder(f,png,route==Replay?&seal:nullptr);
    std::unique_ptr<Store> tee;
    if (route==Tee) tee=std::make_unique<Store>(f,cache,c,fault,true);
    for (size_t at=0;at<raw;at+=step) {
      auto part=Data(src->v).subspan(at,std::min(step,raw-at));
      encoder.append(part);
      if (tee) tee->append(part);
      if (fault==Stop) return; // attempt dropped before either gate
    }
    encoder.end();
    if (tee) tee->end();
  }
  src.reset(); // release PNG reader; only independent owners remain
  if (writer) {
    {
      Store delayed(f,cache,c,fault,route==Stable);
      delayed.append(Data(writer->v).first(raw),route==Early || route==Stable?&writer:nullptr);
      delayed.end();
    } // even an interrupted stable-input session is over before releasing the source
    writer.reset(); // delayed write/close over
  } else if (route==Replay) {
    c.hashed+=c.png;
    if (fault==ReplayDamage) {
      unsigned char byte=0;
      assert(pread(png.fd,&byte,1,49)==1);
      byte^=1;
      assert(pwrite(png.fd,&byte,1,49)==1);
    }
    Store delayed(f,cache,c,fault,true);
    try {
      replay(png,f,seal.get(),c,[&](Data part){ delayed.append(part); });
    } catch (Reject&) {
      assert(fault==ReplayDamage);
      return;
    }
    delayed.end();
  }
  c.tail=true;
  c.atTail=c.live;
  c.atTailCPU=c.cpu;
  // A second consumer requiring a contiguous full CPU input, not a
  // checksum-only consumer. BLAKE3 is its independent content check.
  if (late) {
    if (second) {
      assert(blake3(Data(second->v).first(raw))==t.digest);
      second.reset();
    } else {
      Bytes extra(raw);
      c.extra=raw;
      size_t pos=0;
      replay(png,f,seal.get(),c,[&](Data part) {
        assert(pos+part.size()<=extra.size());
        std::memcpy(extra.data()+pos,part.data(),part.size());
        pos+=part.size();
      });
      assert(pos==raw && blake3(extra)==t.digest);
    }
    c.checked=true;
  }
  png.seal();
  if (fault==Gate) return; // no untrusted publication
  if (!c.warned) cache.publish("cache");
  if (fault==AfterCache) return;
  if (fault==PngIO) {
    assert(rename("p.tmp",".")!=0); // forced rename refusal after cache succeeds
    return;
  }
  png.publish("frame");
}

// Strict hit path: one bounded input, no exposure of unchecked pixels.
// The ordinary stock loader checks the content checksum but not the
// raw digest by default; opt into that check on both sides here.
static bool hit(Frame f,Cost& c) {
  int fd=open("cache",O_RDONLY|O_NONBLOCK|O_CLOEXEC);
  assert(fd>=0);
  struct Close {int fd; ~Close(){close(fd);}} closer{fd};
  try {
    struct stat st{};
    require(fstat(fd,&st)==0 && S_ISREG(st.st_mode) && st.st_size>=133 &&
            size_t(st.st_size)<=128+ZSTD_compressBound(f.size()));
    Bytes h(128);
    size_t pos=0;
    fetch(fd,h,pos,c.input);
    Hash expected;
    std::memcpy(expected.bytes.data(),h.data()+64,32);
    require(h==header(f,expected,st.st_size-128));
    std::unique_ptr<ZSTD_DCtx,decltype(&ZSTD_freeDCtx)> d(ZSTD_createDCtx(),ZSTD_freeDCtx);
    require(d!=nullptr);
    zcheck(ZSTD_DCtx_setParameter(d.get(),ZSTD_d_windowLogMax,24));
    Temp tmp("p.tmp",c.png);
    Png png(f,tmp);
    Bytes input(step),output(step);
    Digest digest;
    bool ended=false;
    while (!ended && pos<size_t(st.st_size)) {
      bool first=pos==128;
      size_t n=std::min(input.size(),size_t(st.st_size)-pos);
      fetch(fd,std::span(input).first(n),pos,c.input);
      if (first) {
        require(input[0]==0x28 && input[1]==0xb5 && input[2]==0x2f && input[3]==0xfd &&
                (input[4]&4) && ZSTD_getFrameContentSize(input.data(),n)==f.size());
      }
      ZSTD_inBuffer in{input.data(),n,0};
      do {
        ZSTD_outBuffer dst{output.data(),output.size(),0};
        auto remain=ZSTD_decompressStream(d.get(),&dst,&in);
        zcheck(remain);
        c.dctx=std::max(c.dctx,ZSTD_sizeof_DCtx(d.get()));
        c.decoded+=dst.pos;
        require(c.decoded<=f.size());
        auto produced=Data(output).first(dst.pos);
        digest.add(produced);
        png.append(produced);
        if (!remain) {
          require(in.pos==n && pos==size_t(st.st_size));
          ended=true;
          break;
        }
        if (in.pos==n && dst.pos<dst.size) break;
      } while (true);
    }
    require(ended && c.decoded==f.size() && digest.get()==expected);
    png.end();
    tmp.seal();
    tmp.publish("frame");
    return true;
  } catch (Reject&) { return false; }
}
