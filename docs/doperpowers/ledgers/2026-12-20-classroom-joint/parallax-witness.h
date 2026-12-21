#pragma once
// Post-publication quality diagnostic. At the worst C preview point,
// separate a change of shutter samples from a change in how they pool.
// No split, tap removal or substituted backdrop drives the actual film.
namespace room::refine {
namespace witness {
constexpr int focus=8*sweep::height+77;
struct Trace {
    ink::TimeRuns noTaps;
    ink::TimeBill tapBill,singleBill;
    sweep::Singletons singles;
    optional<ink::State> prior;
    double sumAlpha=0,minR=1e30,maxR=0;
    int changes=0,pointOnly=0;
    explicit Trace(int n):noTaps(n){}
    void add(int n,int j,int64_t tick,const pqbeam::Record& row,const Light& light){
        const auto s=sweep::read(row).screen;
        const bool split=!prior||!(*prior==s);
        const bool tap=split&&prior&&s.a==prior->a&&illumination_detail::same(s.o,prior->o);
        changes+=split;pointOnly+=tap;
        prior=s;
        auto a=s;a.b={};
        noTaps.add(a,light,tapBill);
        singles.add(s,light,singleBill);
        sumAlpha+=s.a;
        minR=min(minR,light.base.x);maxR=max(maxR,light.base.x);
        cout<<"witnessStep n="<<n<<" j="<<j<<" tick="<<tick<<" split="<<split
            <<" tapOnly="<<tap<<" owner="<<row.owner<<" red="<<s.o.x<<" a="<<s.a
            <<" taps="<<s.b[0]<<","<<s.b[1]<<","<<s.b[2]<<","<<s.b[3]
            <<" edges="<<row.edges.size()<<" lightR="<<light.base.x<<" weight="<<light.alpha<<'\n';
    }
    void report(int n,quality::Signal grouped){
        const auto joined=noTaps.finish(tapBill).base;
        const auto split=singles.output(n);
        check(changes==pointOnly+tapBill.runs,"point split accounting");
        cout<<"witnessAt x=926 y=421 frame=201 n="<<n<<" runs="<<changes<<" tapOnly="<<pointOnly
            <<" meanA="<<sumAlpha/n<<" minR="<<minR<<" maxR="<<maxR
            <<" grouped="<<grouped.rgb.x<<" rounded="<<grouped.bytes.x
            <<" noTaps="<<joined.x<<" singleton="<<split.rgb.x<<'\n';
    }
};

inline void inspect(const World& w,const Reader& full,const Reader48& nested){
    parallax::admit(w,full);
    sweep::singletonControls();
    check(pixel(focus)==Pixel{926,421},"wrong edit witness");
    vector<Pixel> sites;
    for(int i=0;i<sweep::count;++i)sites.push_back(pixel(i));
    constexpr array rates{8,16,24,32,64};
    array<quality::Score,4> jumps;
    array<quality::Field,4> previous;
    for(int f=0;f<2;++f){
        auto solve=[&](const auto& src,int n){
            Trace trace(n);
            auto image=fresh(w,src,sites,f,n,"inspect",[&](int j,int i,const Light& x){
                if(!f||i!=focus)return;
                const auto tick=(200+f)*duration+(2*j+1)*(duration/(2*n));
                trace.add(n,j,tick,src.at(i,f,src.index(f,tick)),x);
            });
            if(f)trace.report(n,image.signal(focus));
            return image;
        };
        array<Image,5> images;
        for(int k=0;k<5;++k)
            images[k]=rates[k]==24?solve(nested,24):solve(full,rates[k]);
        // The two grids overlap at every pilot instant. Also tie the
        // outlier and full-panel squared RGB8 errors back to the edit.
        images[0].compare(fresh(w,nested,sites,f,8,"shared8"));
        quality::Score preview;
        for(int i=0;i<sweep::count;++i)
            preview.add(sites[i],images[0].signal(i)-images[2].signal(i));
        check(preview.sseByte==(f?10676:4654)&&(!f||(preview.atByte==pixel(focus)&&
              preview.channelByte==0&&abs(preview.signedByte)==59)),"wrong C preview witness");
        preview.print("8mid-24mid C "+to_string(200+f));
        for(int k=0;k<4;++k){
            quality::Score value;
            for(int i=0;i<sweep::count;++i){
                auto d=images[k].signal(i)-images.back().signal(i);
                value.add(sites[i],d);
                if(f)jumps[k].add(sites[i],d-previous[k][i]);
                else previous[k].push_back(d);
            }
            value.print(to_string(rates[k])+"mid-64mid C "+to_string(200+f));
        }
    }
    for(int k=0;k<4;++k)jumps[k].print(to_string(rates[k])+"mid-64mid C jump");
}
} // namespace witness
} // namespace room::refine
