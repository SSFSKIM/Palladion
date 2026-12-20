// All nonopaque certified Screen cuts at one original pose. Private
// geometry work comparison, no shade, reference raster, or timing.
// NovaZeeke's Japanese Classroom, via Benedikt Bitterli (CC BY 3.0).
// Preserve the original conversion and licence beside the geometry.
#include <sys/resource.h>
#include "../2026-12-20-classroom/room.h"
#include "../2026-12-20-classroom/index.h"
#include "../2026-12-20-classroom/light.h"
#include "../2026-12-20-classroom/motion.h"
#include "../2026-12-20-classroom-moments/geometry.h"
#include "../2026-12-20-classroom-pool/batch.h"
#include "../2026-12-20-classroom-ink/cut.h"
#include "sparse.h"
#include "rank.h"

namespace room::density {
using Line=motion_detail::Line;
using Sites=std::vector<Pixel>;
using Lines=std::vector<Line>;
constexpr int bandHeight=96;
static_assert(Camera::width*bandHeight<=200000);
constexpr long limit=1L<<30;

// Only this serial process. Never raise a limit, change a hard limit,
// or depend on payload estimates as a process-memory check.
inline long cap(){
#ifdef __linux__
    rlimit r{};
    check(getrlimit(RLIMIT_AS,&r)==0,"cannot read address space limit");
    constexpr rlim_t requested=960UL<<20;
    if(r.rlim_cur>requested){
        r.rlim_cur=requested;
        check(setrlimit(RLIMIT_AS,&r)==0,"cannot lower process address space limit");
    }
    check(getrlimit(RLIMIT_AS,&r)==0&&r.rlim_cur<=requested,"address space cap missing");
    return long(r.rlim_cur);
#else
    return 0; // no address-space cap asserted outside the coordinator Linux run
#endif
}
inline long peakRSS(){
    rusage r{};
    check(getrusage(RUSAGE_SELF,&r)==0&&r.ru_maxrss>0,"missing process peak RSS");
#ifdef __APPLE__
    return long(r.ru_maxrss);
#else
    return long(r.ru_maxrss)*1024;
#endif
}

struct Input {
    int first=-1;
    Sites sites;
    Lines lines;
    explicit Input(const char* path){
        std::ifstream in(path);
        int n=0;
        in>>first>>n;
        check(in&&(first==200||first==535)&&n>0&&n<=Camera::width*Camera::height,
              "expected first (200/535), positive certified subset size");
        sites.reserve(n);lines.reserve(n);
        int previous=-1;
        long boundary=0;
        for(int i=0;i<n;++i){
            int x=-1,y=-1;Line e;
            in>>x>>y>>e.x>>e.y>>e.b;
            check(in&&x>=0&&x<Camera::width&&y>=0&&y<Camera::height,
                  "invalid density coordinate or incomplete record");
            int key=y*Camera::width+x;
            check(key>previous,"density sites must be unique and sorted y,x");
            previous=key;
            check((e.x!=0||e.y!=0)&&std::isfinite(e.x)&&std::isfinite(e.y)&&std::isfinite(e.b),
                  "invalid signed density line");
            // Count but never drop a supplied endpoint or tangent case.
            double lo=e.b+std::min(0.,e.x)+std::min(0.,e.y);
            double hi=e.b+std::max(0.,e.x)+std::max(0.,e.y);
            boundary+=lo>=0||hi<=0;
            sites.emplace_back(x,y);lines.push_back(e);
        }
        in>>std::ws;
        check(in.eof(),"trailing density records");
        std::cout<<"densityInput first="<<first<<" j=0 classroom=59.0625 sites="<<n
                 <<" noStrictStraddle="<<boundary<<" inputBytes="<<bytes(sites,lines)<<std::endl;
    }
    static long bytes(const Sites& s,const Lines& l){
        return long(s.capacity()*sizeof(Pixel)+l.capacity()*sizeof(Line));
    }
};

inline void run(const World& world,const Input& data){
    const Camera c(59.0625); // Mid8 j=0 on classroom f59 for both Screen histories
    joint::Ranked ranked;
    joint::Sparse banded;
    auto result=ranked.solve(world,c,data.sites,data.lines);
    check(result.size()==data.sites.size()&&ranked.uniform.size()==result.size(),
          "missing ranked outputs");
    std::cout<<"densityRanked first="<<data.first<<" passes=1\n";
    ranked.print();
    std::cout<<std::flush;
    long rankPeak=peakRSS(),maxBandInput=0,bands=0,checked=0,proved=0,multi=0,both=0;
    for(size_t i=0;i<data.sites.size();){
        int band=data.sites[i].second/bandHeight;
        size_t end=i+1;
        while(end<data.sites.size()&&data.sites[end].second/bandHeight==band)++end;
        Sites s(data.sites.begin()+i,data.sites.begin()+end);
        Lines l(data.lines.begin()+i,data.lines.begin()+end);
        ++bands;
        maxBandInput=std::max(maxBandInput,Input::bytes(s,l));
        try{
            auto reference=banded.solve(world,c,s,l);
            check(reference.size()==s.size()&&banded.uniform.size()==s.size(),"missing band outputs");
            for(size_t k=0;k<s.size();++k){
                const auto& r=result[i+k];
                bool single=ranked.uniform[i+k];
                if(single!=banded.uniform[k]||!joint::sameCut(r,reference[k])){
                    std::cerr<<"density mismatch site="<<i+k<<" x="<<s[k].first<<" y="<<s[k].second
                             <<" flags="<<single<<","<<banded.uniform[k]
                             <<" owners="<<r.whole.size()<<","<<reference[k].whole.size()<<'\n';
                    throw std::runtime_error("rank vs band flags or ordered fields");
                }
                ++checked;proved+=single;multi+=r.whole.size()>1;
                both+=long(r.in.size()+r.out.size())-long(r.whole.size());
            }
        }catch(...){
            std::cerr<<"density band="<<band<<" start="<<i<<" end="<<end<<'\n';
            throw;
        }
        i=end;
    }
    std::cout<<"densityBanded first="<<data.first<<" passes="<<bands
             <<" height="<<bandHeight<<" peakBandInputBytes="<<maxBandInput<<'\n';
    banded.print();
    const auto& a=ranked.bill;
    check(checked==long(result.size())&&a.query.poses==1&&banded.query.poses==bands&&
          a.query.geometry.pixels==checked&&banded.query.geometry.pixels==checked&&
          a.work.setups==banded.work.setups&&a.work.owners==banded.work.owners&&
          a.work.proof==proved&&banded.work.proof==proved&&
          a.work.both==both&&banded.work.both==both,"density work accounting");
    std::cout<<"densityCompare first="<<data.first<<" bitwise="<<checked
             <<" uniform="<<proved<<" unresolved="<<checked-proved<<" multi="<<multi
             <<" whole="<<a.work.owners<<" in="<<a.work.in<<" out="<<a.work.out
             <<" both="<<both<<" throughRankPeakRSSBytes="<<rankPeak<<'\n';
}
} // namespace room::density

int main(int argc,char** argv)try{
    using namespace room;
    auto capBytes=density::cap();
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::cout<<std::setprecision(15);
    check(argc==2,"expected density CUT_FILE < room.txt");
    joint::sparseControls();
    joint::rankControls();
    density::Input data(argv[1]);
    const World world(std::cin);
    density::run(world,data);
    long rss=density::peakRSS();
    std::cout<<"densityMemory softASBytes="<<capBytes<<" peakRSSBytes="<<rss
             <<" requiredBelowBytes="<<density::limit<<'\n';
    check(rss<density::limit,"density comparison reached 1 GiB");
    std::cout<<"PASS density first="<<data.first<<" sites="<<data.sites.size()<<'\n';
}catch(const std::exception& e){
    std::cerr<<"FAIL density: "<<e.what()<<'\n';
    return 1;
}
