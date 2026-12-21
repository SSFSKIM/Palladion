#pragma once
// Private after scatter-source, -pick and -picture. NovaZeeke's Japanese
// Classroom via Benedikt Bitterli (CC BY 3.0); preserve staged licence.
namespace room::scatter {

// Picks are consumed in arbitrary opaque/mixed order, by Source index,
// until the next prepare. Do not borrow a Picture slot across a write.
// The 17th ID bit covers the whole classroom; wider IDs remain exact.
class Openings {
    using Pick=revision::Pick;
    using H=std::uint16_t;
    using Word=std::uint64_t;
    static constexpr size_t width=64,limit=512;
    using Half=std::array<H,width>;
    struct Page {
        Half low;
        Word ready=0,screen=0,bit16=0;
        std::unique_ptr<Half> upper;
    };
    struct Batch {
        std::array<H,limit> local;
        std::vector<Pixel> pixels;
    };
    std::vector<Page> pages;
    size_t size=0,extensions=0,high=0,held=0,pagePeak=0,upperPeak=0;
    size_t requestPeak=0,resultPeak=0,frames=0,scanned=0,active=0;
    size_t labels=0,priors=0,inherited=0,inheritedSky=0,coldRays=0,reveals=0;
    size_t batches=0,issued=0,sky=0;
    mutable size_t reads=0;
    RayBill scalar;
    friend void openingControls();

    void reset(size_t n){
        check(n<=16200,"opening population");
        size=n;
        extensions=0;
        pages.clear();
        const auto count=(n+width-1)/width;
        if(pages.capacity()<count)std::vector<Page>().swap(pages);
        pages.resize(count);
        pagePeak=std::max(pagePeak,pages.capacity()*sizeof(Page));
    }
    void put(size_t i,Pick pick){
        auto& p=pages[i/width];
        const auto k=i%width;
        const Word bit=Word{1}<<k;
        check(!(p.ready&bit),"duplicate opening");
        p.low[k]=H(pick.id);
        if(pick.id&0x10000u)p.bit16|=bit;
        if(pick.id>>17){
            if(!p.upper){p.upper=std::make_unique<Half>();++extensions;}
            (*p.upper)[k]=H(pick.id>>17);
        }
        if(pick.screen)p.screen|=bit;
        p.ready|=bit;
    }
    void route(const Source& input,const Picture& picture,size_t i,int f,bool cold,Batch& q){
        ++scanned;
        if(!input.active(i,f))return;
        ++active;
        if(const auto id=input.owner(i,f)){
            ++labels;
            put(i,{id,true});
            return;
        }
        if(!cold){
            ++priors;
            const auto old=picture.selected(input.slot(i),f);
            if(!old.screen){
                ++inherited;
                inheritedSky+=old.id==0;
                put(i,old);
                return;
            }
            ++reveals;
        }else ++coldRays;
        if(!q.pixels.capacity())q.pixels.reserve(std::min(limit,size));
        q.local[q.pixels.size()]=H(i);
        q.pixels.push_back(input.pixel(i));
    }
    void accept(const Batch& q,size_t j,Hit h){
        put(q.local[j],{std::uint32_t(h.face+1),false});
        ++issued;
        sky+=h.face<0;
    }

public:
    Pick get(size_t i)const{
        check(i<size,"opening local index");
        const auto& p=pages[i/width];
        const auto k=i%width;
        const Word bit=Word{1}<<k;
        check(p.ready&bit,"inactive opening");
        ++reads;
        const std::uint32_t upper=p.upper?(*p.upper)[k]:0;
        return {p.low[k]|(p.bit16&bit?0x10000u:0u)|(upper<<17),bool(p.screen&bit)};
    }
    // The scalar nearest-hit oracle is verification only, not playback.
    size_t objectBytes()const{return sizeof(*this)-sizeof(scalar);}
    size_t bytes()const{return objectBytes()+pages.capacity()*sizeof(Page)+extensions*sizeof(Half);}
    size_t peak()const{return std::max(high,bytes());}

    void prepare(Open& picker,const World& w,const Source& input,const Picture& picture,
                 int f,bool cold,revision::RefillAudit& log){
        check(f==0||f==1,"opening frame");
        ++frames;
        reset(input.size());
        Batch q;
        const Camera eye(59+f);
        // Count the returned hit storage here, NOT again as Open's
        // peakOutput. Open's internal partition scratch, the independent
        // audit log and verifier temporaries belong to their own bills.
        auto meter=[&](size_t output){
            const auto request=q.pixels.capacity()*sizeof(Pixel);
            requestPeak=std::max(requestPeak,request);
            resultPeak=std::max(resultPeak,output);
            high=std::max(high,bytes()+sizeof(Batch)+request+output);
        };
        auto flush=[&]{
            ++batches;
            const auto hits=picker.solve(w,f,q.pixels);
            check(hits.size()==q.pixels.size(),"missing opening results");
            for(size_t j=0;j<hits.size();++j){
                const auto p=q.pixels[j];
                const auto h=hits[j];
                accept(q,j,h);
                log.record(p,f,h);
                const Hit ref=nearest(w,eye,motion_detail::rayAt(eye,p,motion_detail::lanes[0]),scalar);
                check(h.face==ref.face&&revision::same(h.depth,ref.depth),"opening ID or depth");
            }
            meter(sizeof(hits)+hits.capacity()*sizeof(Hit));
            q.pixels.clear();
        };
        for(size_t i=0;i<size;++i){
            route(input,picture,i,f,cold,q);
            if(q.pixels.size()==limit)flush();
        }
        if(!q.pixels.empty())flush();
        meter(0);
        held=std::max(held,bytes());
        upperPeak=std::max(upperPeak,extensions*sizeof(Half));
    }

    void print(const char* label)const{
        check(active==labels+inherited+issued&&issued==coldRays+reveals&&
              priors==inherited+reveals&&issued==size_t(scalar.rays),"opening bill");
        std::cout<<"opaquePick stage="<<label<<" frames="<<frames<<" scanned="<<scanned
                 <<" active="<<active<<" screen="<<labels<<" priorReads="<<priors
                 <<" inherited="<<inherited<<" inheritedSky="<<inheritedSky
                 <<" cold="<<coldRays<<" reveals="<<reveals<<" rays="<<issued<<" sky="<<sky
                 <<" batches="<<batches<<" limit="<<limit<<" reads="<<reads
                 <<" scalarBoxes="<<scalar.boxes<<" scalarTests="<<scalar.tests<<'\n';
        std::cout<<"opaquePickStorage stage="<<label<<" object_B="<<objectBytes()
                 <<" scalarAuditOnly_B="<<sizeof(scalar)
                 <<" pagePeak_B="<<pagePeak<<" extensionPeak_B="<<upperPeak
                 <<" queue_B="<<sizeof(Batch)<<" requestPeak_B="<<requestPeak
                 <<" returnedPeak_B="<<resultPeak<<" held_B="<<bytes()<<" heldPeak_B="<<held
                 <<" preparePeak_B="<<peak()<<" retainedHits_B=0\n";
    }
};

// Selection and address tests. pickControls separately tests traversal,
// and prepare checks the actual returned depth bits for every request.
inline void openingControls(){
    using Pick=revision::Pick;
    Picture picture(400);
    Source source;
    source.reserve(66);
    for(size_t i=0;i<66;++i){
        pqbeam::Site s{};
        s.x=10+int(i);
        // Even an opaque endpoint can require a genuine opening query.
        for(auto& r:s.steps)r.raw[3]=0x3c00;
        s.steps[0].owner=i==63?UINT32_MAX:(i==64?7u:0u);
        s.steps[8].owner=i==1?0u:17u;
        const size_t slot=2*i+29;
        source.put(s,slot,i==1?0xff00:(i==65?0x00ff:0xffff));
        revision::Frame prior{};
        prior.selected=i==0?Pick{0,false}:i==2?Pick{103832,false}:Pick{7,true};
        picture.put(slot,0,prior);
    }
    Openings o;
    Openings::Batch q;
    o.reset(source.size());
    for(size_t i=0;i<source.size();++i)o.route(source,picture,i,0,false,q);
    check(q.pixels.size()==61&&q.pixels.front()==Pixel{13,0}&&q.pixels.back()==Pixel{75,0},
          "opening reveal routing");
    // 3..62 inclusive and 65: skip both covered labels and the inactive
    // half. A revealed face can coincide numerically with its old label.
    for(size_t j=0;j<q.pixels.size();++j)o.accept(q,j,j?Hit{-1,0}:Hit{6,1});
    auto rejects=[&](size_t i){
        try{(void)o.get(i);}catch(const std::runtime_error&){return true;}
        return false;
    };
    check(o.get(0)==Pick{0,false}&&o.get(2)==Pick{103832,false}&&o.get(3)==Pick{7,false}&&
          o.get(63)==Pick{UINT32_MAX,true}&&o.get(64)==Pick{7,true}&&o.get(65)==Pick{0,false}
          &&rejects(1)&&rejects(66),"opening namespace, local index or extent");
    q.pixels.clear();
    o.reset(source.size());
    for(size_t i=0;i<source.size();++i)o.route(source,picture,i,1,true,q);
    check(q.pixels.size()==1&&q.pixels[0]==Pixel{11,0}&&rejects(1),"opening cold request");
    o.accept(q,0,{131071,1});
    check(o.get(1)==Pick{131072,false}&&o.get(63)==Pick{17,true}&&rejects(65),
          "stale opening page or inactive half");
    std::cout<<"opaquePickControls sky=1 collision=1 wide=1 slot=1 reveal=1 opaque=1 reset=1\n";
}
} // namespace room::scatter
