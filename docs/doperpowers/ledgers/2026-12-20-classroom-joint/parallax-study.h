#pragma once
// Joint post-render study. Full Screen clocks come from the guarded SDK
// driver. Only the stock 8/24 pictures and tags enter the viewer stream;
// the alternate grouping has no effect on receipt state or donor choice.
#include "parallax-pick.h"
#include "parallax-switch.h"
#include "parallax-increment.h"
#include "parallax-bounded.h"
#include "parallax-sparse-soft.h"
#include "parallax-hold.h"
#include "parallax-islands.h"

namespace room::refine::study {
using Alternative=array<vector<V>,2>;

// Replay route when a full 24mid stock image and immutable source
// poses are already available. Decode only the two state slots needed
// by adjacent comparisons, including while rebuilding a spilled prefix.
struct Window {
    const Reader48& src;
    int f,i;
    mutable array<int,2> keys{-1,-1};
    mutable array<ink::State,2> states{};
    mutable size_t loads=0;

    ink::State operator[](int j)const{
        const int k=j%2;
        if(keys[k]!=j){
            ++loads;
            keys[k]=j;
            states[k]=sweep::read(src.at(i,f,2*j+1)).screen;
        }
        // By value: a flush may rebuild a prefix before this new
        // boundary's pending state is consumed.
        return states[k];
    }
};

inline void replay(int r,int f,const nearby::Sample& sample,const vector<V>& expected){
    using sparse_soft_detail::Plan;
    Plan plan([&](int i,int j){return sample.src.at(i,f,2*j+1).raw;});
    Bounded ring;
    size_t reads=0;
    auto output=vector<V>(sweep::count);
    for(int i=0;i<sweep::count;++i)if(!plan.has(i))output[i]=sample.images[f].data[i].codes.base;
    plan.dispatch([&](int i){
        Window pair{sample.src,f,i};
        output[i]=ring.scan(pair,sample.light[f][i]);
        reads+=pair.loads;
    });
    for(int i=0;i<sweep::count;++i)
        check(illumination_detail::same(output[i],expected[i]),"combined sparse bounded resolve");
    cout<<"studyReplay r="<<r<<" frame="<<200+f<<" selected="<<plan.selected
        <<" decodeSteps="<<reads<<" raw_B="<<reads*sizeof(sparse_soft_detail::Raw)
        <<" packedPlanReads="<<plan.cost.reads<<" pair_B="<<sizeof(Window)
        <<" fixedWork_B="<<sizeof(Plan)+max(sizeof(sparse_soft_detail::Window),
             sizeof(sparse_soft_detail::Batch)+sizeof(Bounded)+sizeof(Window))
        <<" output_B="<<output.capacity()*sizeof(V)<<" exact="<<output.size()<<'\n';
    cout<<"studyReplayBill frame="<<200+f<<' ';
    ring.print(r);
}

struct Open {
    const Reader48& src;
    int64_t opening(int f)const{return src.tick(f,0);}
    uint32_t label(int i,int f)const{return src.at(i,f,0).owner;}
};

inline void checkPicks(const World& w,const Open& open,const parallax::OpeningPicks& picks){
    RayBill bill;
    for(int f=0;f<2;++f){
        const auto c=parallax::pose(w,(200+f)*duration,200*duration);
        for(int i=0;i<sweep::count;++i){
            const auto h=nearest(w,c,motion_detail::rayAt(c,pixel(i),motion_detail::lanes[0]),bill);
            const auto p=picks.at(i,f);
            const auto id=open.label(i,f);
            check(p.screen==bool(id)&&p.id==(id?id:uint32_t(h.face+1)),"wrong viewer opening");
        }
    }
}

inline void exportPair(ostream& out,const Image& stock,const vector<V>& other){
    for(int mode=0;mode<2;++mode)for(int y=0;y<sweep::height;++y)for(int x=0;x<sweep::width;++x){
        int i=x*sweep::height+y;
        auto rgb=mode?motion_detail::rounded(other.at(i)):stock.signal(i).bytes;
        for(int c=0;c<3;++c){
            check(rgb[c]>=0&&rgb[c]<=255,"study export outside RGB8");
            out.put(char(uint8_t(rgb[c])));
        }
    }
}

// Cold per frame. This run uses site-major order; the real split
// publication tests the same 16-entry view in pose-major order.
template<unsigned N>
inline void tiny(int r,int f,const nearby::Sample& sample){
    Image out;
    ink::TimeBill bill;
    Tiny<N> view;
    for(int i=0;i<sweep::count;++i){
        ink::TimeRuns group(24);
        for(int j=0;j<24;++j){
            auto state=sweep::read(sample.src.at(i,f,2*j+1)).screen;
            group.add(state,sample.light[f][i][j],bill,view);
        }
        out.data[i]={group.finish(bill,view),group.closedBase,group.closedEdit};
    }
    out.compare(sample.images[f]);
    view.report(r,f,24,bill,"site");
}

inline void run(const World& w,const filesystem::path& dir,const char* output){
    vector<Pixel> sites;
    for(int i=0;i<sweep::count;++i)sites.push_back(pixel(i));
    check(filesystem::symlink_status(output).type()==filesystem::file_type::not_found,
          "occupied panel proof");
    ostringstream out;
    out.exceptions(ios::failbit|ios::badbit);
    unique_ptr<nearby::Sample> previous;
    array<Switch,2> wire{Switch(0),Switch(1)};
    constexpr array order{"69.995","69.990","35","105","70","69.995"};
    for(int r=0;r<int(order.size());++r){
        const string lift=order[r];
        cout<<"studyBegin r="<<r<<" lift="<<lift<<endl;
        auto sample=make_unique<nearby::Sample>(w,sites,(dir/lift).string());
        const Open open{sample->src};
        const parallax::OpeningPicks picks(w,open);
        for(int f=0;f<2;++f){
            auto image=fresh(w,sample->src,sites,f,8,"study8");
            wire[f].preview(r,image,picks);
        }
        for(int f=0;f<2;++f)wire[f].finish(r,sample->images[f],picks);
        cout<<"studyPublished r="<<r<<" frames=2 rates=8,24 tags="<<2*sweep::count
            <<" link_B="<<wire[0].bytes()+wire[1].bytes()<<endl;
        checkPicks(w,open,picks);

        Bounded b;
        soft::Bill reference;
        Alternative alternative;
        for(int f=0;f<2;++f){
            if(previous)increment(r,f,*previous,*sample);
            tiny<1>(r,f,*sample);
            tiny<16>(r,f,*sample);
            tiny<64>(r,f,*sample);
            auto& result=alternative[f];
            result.reserve(sweep::count);
            for(int i=0;i<sweep::count;++i){
                soft::States states;
                for(int j=0;j<nearby::steps;++j)
                    states[j]=sweep::read(sample->src.at(i,f,2*j+1)).screen;
                const auto& lights=sample->light[f][i];
                const V codes=b.scan(states,lights);
                const V expected=soft::scan(states,lights,64,reference);
                check(illumination_detail::same(codes,expected),"bounded chain changed soft film");
                result.push_back(codes);
            }
            sparseSoft(r,f,*sample,result);
            replay(r,f,*sample,result);
            islands(r,f,*sample,result);
            exportPair(out,sample->images[f],result);
        }
        b.print(r);
        holdSoft(r,*sample,alternative);
        cout<<"studyVerified r="<<r<<" pixels="<<2*sweep::count<<" runs="<<reference.runs
            <<" views="<<reference.views<<" links="<<reference.linked
            <<" chain="<<reference.peakChain<<" mismatches=0"<<endl;
        previous=std::move(sample);
    }
    tinyControls();
    boundedControls();
    switchControls();
    const auto bytes=out.view();
    constexpr size_t stride=4*3*sweep::count;
    check(bytes.size()==order.size()*stride&&bytes.substr(0,stride)==bytes.substr(bytes.size()-stride),
          "wrong proof or failed return");
    auto* file=std::fopen(output,"wbx");
    check(file!=nullptr,"exclusive study export");
    const auto written=std::fwrite(bytes.data(),1,bytes.size(),file);
    const auto status=std::fclose(file);
    check(!status&&written==bytes.size(),"incomplete study export");
}
} // namespace room::refine::study

int main(int argc,char** argv)try{
    room::check(argc==3,"expected five-clock directory and new RGB path");
    std::cout<<std::setprecision(15);
    const room::World w(std::cin);
    room::refine::study::run(w,argv[1],argv[2]);
    std::cout<<"PASS panel-study exposures=12 publications=24 tags=17280\n";
    return 0;
}catch(const std::exception& e){
    std::cerr<<"FAIL panel-study: "<<e.what()<<'\n';
    return 1;
}
