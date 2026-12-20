// Private synchronous, reliable ordered link for this one viewport.
// No sender image, frame cache or shared owner table. Only the receiver
// holds the final contiguous picture and its opening ordinals.
namespace patch {
using namespace shutter;
static_assert(cells<=1u<<17);
constexpr Word mask=(1u<<17)-1;

struct Canvas {
  std::vector<Word> rgba=std::vector<Word>(pixels), owner=std::vector<Word>(pixels), labels;
  bool valid=false;
  Word next=0;
  size_t applied=0;

  void begin(bool cold,std::span<const Word> map) {
    check(cold || valid,"patch without receiver");
    valid=false;
    applied=next=0;
    labels.assign(map.begin(),map.end());
  }
  void accept(std::span<const Word> words) {
    while (!words.empty()) {
      const auto header=words.front();
      const Word id=header&mask;
      check(id>=next && id<cells,"unordered patch");
      next=id+1;
      ++applied;
      words=words.subspan(1);
      Received v{};
      for (Word i=0;i<16;++i) {
        if (!i || (header & (1u<<(16+i)))) {
          check(words.size()>=2 && words[1]<=labels.size(),"bad patch record");
          v={words[0],words[1]};
          words=words.subspan(2);
        }
        const auto p=index(id,i);
        rgba[p]=v.rgba;
        owner[p]=v.owner;
      }
    }
  }
  void end(bool cold) {
    check(!cold || applied==cells,"incomplete restart");
    valid=true;
  }
};

struct Writer {
  Canvas& receiver;
  std::array<Word,4096> buffer;
  size_t used=0, sent=0, bursts=0, comparisons=0, literals=0, flat=0;
  size_t header=0;
  Received previous{};

  explicit Writer(Canvas& r):receiver(r) {}
  void flush() {
    if (!used) return;
    receiver.accept({buffer.data(),used});
    sent+=used*sizeof(Word);
    used=0;
    ++bursts;
  }
  bool want_restore(Word) const { return true; }
  void classification(Word,Word,bool,bool,Word) {}
  void step(Word,Word,const Raw&) {}

  void pixel(Word p,Word tag,const Sample& s) {
    const Word i=(p/width%4)*4+p%4;
    if (!i) {
      if (used+33>buffer.size()) flush();
      header=used++;
      buffer[header]=p/width/4*cols+p%width/4;
      ++flat;
    } else {
      // 17 address bits leave exactly 15 in-cell transitions. Include
      // ownership even on a perfectly flat colour or a transparent pick.
      ++comparisons;
      if (previous.rgba==s.rgba && previous.owner==tag) return;
      if (buffer[header]<=mask) --flat;
      buffer[header]|=1u<<(16+i);
    }
    previous={s.rgba,tag};
    buffer[used++]=s.rgba;
    buffer[used++]=tag;
    ++literals;
  }
  void constant_pixel(Word p,Word tag,const Sample& s) {
    pixel(p,tag,s);
  }
};

TEST(Authored, Transport) {
  const auto* path=std::getenv("PLD_MOTION_ILLUSTRATION");
  ASSERT_TRUE(path && *path);
  AuthoredInput input(path);
  ThreadPool pool(1);
  Projector q(input.resources(),pool,Producer::Repair::OnDemand);
  Canvas canvas;
  for (int position:{274,275,295,310,274,200,290,330}) {
    SCOPED_TRACE(position);
    const auto& frame=input.expand(position,&q);
    if (!input.admitted) {
      EXPECT_TRUE(position==200 || position==330);
      canvas.valid=false;
      continue;
    }
    const auto e=q.producer().exposure();
    ASSERT_EQ(e.cold,!canvas.valid);
    canvas.begin(e.cold,e.labels);
    Writer writer(canvas);
    const auto work=merge<8,true>(e,writer,input.background());
    writer.flush();
    canvas.end(e.cold);
    ASSERT_EQ(canvas.applied,work.emitted);
    // Render stock after the last packet. Test every pixel, including
    // untouched cells and restored old-only coverage after a backwards seek.
    Truth truth;
    Result cost;
    truth.build(frame,pool,cost,input.background(),steps);
    for (Word p=0;p<pixels;++p) {
      const Word owner=canvas.owner[p];
      if (canvas.rgba[p]!=truth.result[p].rgba || owner!=truth.owner[p] ||
          (owner ? canvas.labels.at(owner-1) : 0)!=truth.pick[p])
        mismatch("transport",p,0);
    }
    const size_t map=e.labels.size_bytes();
    const size_t post=map+4*work.emitted+8*(16*work.emitted-15*writer.flat);
    const size_t actual=map+writer.sent;
    std::cout<<"transport frame="<<position<<" cold="<<e.cold<<" sites="<<work.sites
             <<" applied="<<canvas.applied<<" restored="<<work.restored<<" flat="<<writer.flat
             <<" literals="<<writer.literals<<" comparisons="<<writer.comparisons
             <<" bursts="<<writer.bursts<<" staging_B="<<sizeof(writer)
             <<" labels_B="<<map<<" post_B="<<post<<" sent_B="<<actual
             <<" receiver_B="<<capacity(canvas.rgba)+capacity(canvas.owner)+capacity(canvas.labels)
             <<" scatter_B="<<canvas.applied*16*sizeof(Received)<<std::endl;
    EXPECT_LT(actual,post)<<"must also compress partially repeated cells";
  }
}
} // namespace patch
