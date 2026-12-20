// NovaZeeke's Japanese Classroom, CC BY 3.0; Mitsuba version by
// Benedikt Bitterli. Stage the credited conversion including LICENSE.txt.
// Private CPU discriminator, no native path or timing.
#include "../2026-12-20-classroom/room.h"
#include "../2026-12-20-classroom/index.h"
#include "../2026-12-20-classroom/light.h"
#include "../2026-12-20-classroom/motion.h"
#include "../2026-12-20-classroom-clock/clock.h"
#include "../2026-12-20-classroom-moments/geometry.h"
#include "../2026-12-20-classroom-moments/illumination.h"
#include "../2026-12-20-classroom-pool/batch.h"
#include "../2026-12-20-classroom-pool/response.h"
#include "../2026-12-20-classroom-pool/schedule.h"
#include "../2026-12-20-classroom-time/picks.h"
#include "../2026-12-20-classroom-ink/transfer.h"
#include "../2026-12-20-classroom-ink/cut.h"
#include "../2026-12-20-classroom-ink/plane.h"
#include "../2026-12-20-classroom-ink/reference.h"
#include "../2026-12-20-classroom-ink/measure.h"
#include "../2026-12-20-classroom-ink/evaluate.h"
#include "../2026-12-20-classroom-ink/compare.h"

#include "link.h"
#include "sparse.h"
#include "consume.h"
#include "interface.h"
#include "beam.h"
#include "polygons.h"
#include "integral.h"
#include "directscore.h"
#include "directpath.h"

#include "revision-check.h"
#include "quality-score.h"
#include <cstdio>
#include <filesystem>

namespace room::quality {
namespace bt=beam_trial;
namespace fs=std::filesystem;
using std::array;
using std::vector;
using std::string;
using std::cout;
using Pair=beam::Pair;

// A finite-difference support is the union of its endpoint supports.
// These masks are diagnostics only; every site is rendered both ways.
enum : unsigned { Edge=1, Mixed=2, Changed=4, Transmission=8 };
struct Contrast {
    Field values=Field(count);
    vector<unsigned> flags=vector<unsigned>(count);
};
inline Contrast difference(const Contrast& a,const Contrast& b){
    Contrast r;
    for(int i=0;i<count;++i){
        r.values[i]=a.values[i]-b.values[i];
        r.flags[i]=a.flags[i]|b.flags[i];
    }
    return r;
}

struct Endpoint {
    Field all=Field(count),whole=Field(count);
    Contrast residual;
};
struct PairView {
    array<Endpoint,2> frame;
    Contrast jump;
};

inline void writeCrop(const fs::path& dir,const string& label,const Field& field){
    string header="P6\n180 90\n255\n";
    vector<unsigned char> data(header.begin(),header.end());
    for(int y=0;y<height;++y)for(int x=0;x<width;++x){
        auto rgb=field.at(x*height+y).bytes;
        for(int k=0;k<3;++k){
            check(rgb[k]>=0&&rgb[k]<=255&&std::floor(rgb[k])==rgb[k],"invalid crop code");
            data.push_back(static_cast<unsigned char>(rgb[k]));
        }
    }
    auto path=dir/(label+".ppm");
    auto* out=std::fopen(path.c_str(),"wbx");
    check(out!=nullptr,"expected a new crop file");
    auto written=std::fwrite(data.data(),1,data.size(),out);
    int closed=std::fclose(out);
    check(closed==0&&written==data.size(),"short crop write");

    // Independently walk the materialized file in scanline order.
    std::ifstream in(path,std::ios::binary);
    string magic;int w=0,h=0,m=0;
    in>>magic>>w>>h>>m;
    check(in&&magic=="P6"&&w==width&&h==height&&m==255&&in.get()=='\n',"wrong crop header");
    for(int y=top;y<top+height;++y)for(int x=left;x<left+width;++x){
        auto i=(x-left)*height+y-top;
        check(pixel(i)==Pixel{x,y},"transposed preview");
        for(int k=0;k<3;++k)check(in.get()==int(field[i].bytes[k]),"wrong preview sequence");
    }
    check(in.peek()==EOF&&!in.bad(),"trailing crop data");
    cout<<"qualityCrop "<<label<<" bytes="<<written<<'\n';
}

// Eight-connected clustering would connect diagonal contacts that are
// not neighbours in either finite-difference operator. Use four here.
inline void clusters(const string& label,const Field& field){
    vector<bool> live(count);
    for(int i=0;i<count;++i)live[i]=peak(field[i].bytes)>0;
    long groups=0,singles=0,active=0;
    size_t largest=0;
    Pixel lo{},hi{};
    for(int i=0;i<count;++i)if(live[i]){
        ++groups;
        vector<int> queue{i};
        live[i]=false;
        auto a=pixel(i),b=a;
        auto push=[&](int k){
            if(!live[k])return;
            live[k]=false;queue.push_back(k);
            auto p=pixel(k);
            a.first=std::min(a.first,p.first);a.second=std::min(a.second,p.second);
            b.first=std::max(b.first,p.first);b.second=std::max(b.second,p.second);
        };
        for(size_t q=0;q<queue.size();++q){
            int k=queue[q];
            if(k>=height)push(k-height);
            if(k+height<count)push(k+height);
            if(k%height)push(k-1);
            if(k%height!=height-1)push(k+1);
        }
        active+=long(queue.size());singles+=queue.size()==1;
        if(queue.size()>largest){largest=queue.size();lo=a;hi=b;}
    }
    cout<<"qualityComponents "<<label<<" active="<<active<<" count="<<groups
        <<" singles="<<singles<<" largest="<<largest<<" inclusiveBox="<<lo.first<<","<<lo.second
        <<":"<<hi.first<<","<<hi.second<<'\n';
}
inline void describe(const string& label,const Contrast& field,bool edits=false){
    report(label+" full",field.values);
    auto mask=[&](unsigned bit,const char* name){
        score(field.values,[&](int i){return field.flags[i]&bit;}).print(label+" "+name);
    };
    mask(Edge,"boundary");mask(Mixed,"mixed");
    if(edits){mask(Changed,"recordChange");mask(Transmission,"fieldChange");}
    clusters(label,field.values);
}

struct Work {
    boundary::Geometry geometry;
    bt::Cost whole,all;
    long visible=0,edges=0,mixed=0,uniformProof=0,clearEdges=0,opaque=0,hardOwners=0;
    double maxBatch=0;
    void print(const string& label)const{
        check(visible+opaque==16*count&&all.conditioned==edges&&whole.independent==visible&&
              all.runs.runs==whole.runs.runs,"quality work drift");
        cout<<"qualityScene "<<label<<" visible="<<visible<<" opaque="<<opaque
            <<" boundary="<<edges<<" roundedClear="<<clearEdges<<" mixed="<<mixed
            <<" owners="<<hardOwners<<" proved="<<uniformProof<<" batchGap="<<maxBatch<<'\n';
        geometry.print();
        whole.print(bt::Whole,visible,2*count);all.print(bt::All,visible,2*count);
    }
};

struct Fold {
    ink::Runs all,whole;
    array<ink::State,8> keys{};
    array<Light,8> light{};
    unsigned flags=0;
};
inline Endpoint render(const World& w,const Pair& src,int f,Work& work){
    vector<Fold> stream(count);
    for(int j=0;j<8;++j){
        auto c=bt::pose(f,j);
        vector<joint::Input> rows(count);
        vector<bool> hard(count,false);
        for(int i=0;i<count;++i){
            auto& d=rows[i];d=src.read(i,f,j);
            check(!d.cut&&d.screen.a>=0&&d.screen.a<=1,"invalid direct row");
            hard[i]=d.screen.a<1&&src.step(i,f,j).type==bt::Type::Boundary;
        }
        auto cells=work.geometry.solve(w,c,src.sites,rows,hard);
        check(cells.size()==count,"incomplete quality geometry");
        for(int i=0;i<count;++i){
            auto p=pixel(i);
            auto& state=rows[i].screen;
            auto& cell=cells[i];
            auto& s=stream[i];
            Light unweighted,weighted;
            if(state.a==1)++work.opaque;
            else{
                ++work.visible;
                check(src.step(i,f,j).type!=bt::Type::Zero,"visible zero mass in crop");
                unweighted=work.whole.whole(w,c,p,cell.cut.whole);
                if(hard[i]){
                    ++work.edges;work.clearEdges+=state.a==0;work.uniformProof+=cell.uniform;
                    work.hardOwners+=long(cell.cut.whole.size());
                    s.flags|=Edge;
                    // Diagnostic only: at least two substantial owners on
                    // the same step as this cut; never used to gate All.
                    if(std::count_if(cell.cut.whole.begin(),cell.cut.whole.end(),
                                     [](auto& part){return part.mass>motion_detail::eps;})>1){
                        ++work.mixed;s.flags|=Mixed;
                    }
                    boundary::Mass m;
                    weighted=work.all.apply(w,c,p,src.edges(i,f,j),cell.pieces,m);
                }else weighted=work.all.whole(w,c,p,cell.cut.whole);
            }
            s.keys[j]=state;s.light[j]=weighted;
            s.whole.add(state,unweighted,work.whole.runs);
            s.all.add(state,weighted,work.all.runs);
        }
    }
    Endpoint out;
    ink::RunBill backward;
    for(int i=0;i<count;++i){
        auto& s=stream[i];
        auto a=s.all.finish(work.all.runs),b=s.whole.finish(work.whole.runs);
        auto audit=ink::batch(s.keys,s.light,backward);
        work.maxBatch=std::max(work.maxBatch,peak(a.base-audit.base));
        check(work.maxBatch<1e-8,"All backward reduction mismatch");
        if(!(s.flags&Edge))
            check(revision::same(a,b)&&revision::same(s.all.closedBase,s.whole.closedBase),
                  "non-boundary colour changed");
        out.all[i]=make(a.base,s.all.closedBase);
        out.whole[i]=make(b.base,s.whole.closedBase);
        out.residual.values[i]=out.whole[i]-out.all[i];
        out.residual.flags[i]=s.flags;
    }
    return out;
}

inline PairView study(const World& w,const Pair& src,const string& name,const fs::path& dir){
    check(src.first==200&&src.sites.size()==count,"expected full illustration window");
    for(int i=0;i<count;++i)check(src.sites[i]==pixel(i),"wrong contiguous window");
    Work work;
    PairView result;
    for(int f=0;f<2;++f){
        auto& r=result.frame[f];r=render(w,src,f,work);
        auto id=name+"-"+std::to_string(200+f);
        writeCrop(dir,id+"-all",r.all);
        writeCrop(dir,id+"-whole",r.whole);
        describe(id,r.residual);
    }
    work.print(name);
    result.jump=difference(result.frame[1].residual,result.frame[0].residual);
    describe(name+"-jump",result.jump);
    return result;
}

// Change in estimator difference between revisions, not damage
// discovery. Every output has been independently rebuilt already.
inline void edits(const string& label,const Pair& a,const PairView& l,const Pair& b,const PairView& r){
    array<Contrast,2> diff;
    long records=0,fields=0,sites=0;
    for(int f=0;f<2;++f){
        auto& d=diff[f];d=difference(r.frame[f].residual,l.frame[f].residual);
        for(int i=0;i<count;++i){
            for(int j=0;j<8;++j){
                auto& old=a.step(i,f,j);auto& now=b.step(i,f,j);
                if(!revision::same(old,now)){d.flags[i]|=Changed;++records;}
                if(!revision::sameField(old,now)){d.flags[i]|=Transmission;++fields;}
            }
            if(!(d.flags[i]&Changed)){
                auto& v=d.values[i];
                check(peak(v.rgb)==0&&peak(v.bytes)==0&&v.y==0,"nonlocal edit residual");
            }else ++sites;
        }
        describe(label+"-"+std::to_string(200+f),d,true);
    }
    cout<<"qualityChange "<<label<<" records="<<records<<" fields="<<fields<<" endpoints="<<sites<<'\n';
    describe(label+"-jump",difference(diff[1],diff[0]),true);
}

inline void run(const World& w,const char* const* paths,const fs::path& dir){
    check(fs::is_directory(dir)&&!fs::is_symlink(dir)&&fs::is_empty(dir),"need empty output directory");
    const Pair a(paths[0]),b(paths[1]),c(paths[2]);
    cout<<"qualityWindow x="<<left<<" y="<<top<<" width="<<width<<" height="<<height
        <<" contrast=whole-minus-all baseRGB=1\n";
    auto A=study(w,a,"A",dir);
    auto B=study(w,b,"B",dir);
    auto C=study(w,c,"C",dir);
    edits("AB",a,A,b,B);edits("BC",b,B,c,C);edits("AC",a,A,c,C);
}
} // namespace room::quality

int main(int argc,char** argv)try{
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::cout<<std::setprecision(15);
    room::check(argc==5,"expected COLD FRESH1 FRESH2 OUTPUT_DIRECTORY");
    room::quality::scoreControls();
    room::ink::controls();
    room::joint::sparseControls();
    room::boundary::polygonControls();
    const room::World w(std::cin);
    room::quality::run(w,argv+1,argv[4]);
    std::cout<<"PASS quality sites=16200 images=12\n";
}catch(const std::exception& e){
    std::cerr<<"FAIL classroom quality: "<<e.what()<<'\n';
    return 1;
}
