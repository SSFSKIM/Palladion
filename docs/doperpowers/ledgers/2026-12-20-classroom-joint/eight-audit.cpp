// Private after-the-fact check only. Launch *after* MID and LEFT
// are independently published and the two display solves finish.
// The dense SDK comparison does not select or prepare their samples.
#include "../../../../perf/c11/pq_incremental/n1/beam_eight.h"
#include "../../../../perf/c11/pq_incremental/n1/beam_time.h"

namespace {
using pqbeam::Record;
constexpr int64_t frame=705600000/60;
constexpr int sites=1440;

bool field(const Record& a,const Record& b){
    if(a.type!=b.type||a.edges.size()!=b.edges.size())return false;
    using Bits=std::array<uint64_t,5>;
    for(size_t i=0;i<a.edges.size();++i)
        if(std::bit_cast<Bits>(a.edges[i])!=std::bit_cast<Bits>(b.edges[i]))return false;
    return true;
}
bool same(const Record& a,const Record& b){
    return a.raw==b.raw&&a.owner==b.owner&&field(a,b);
}

struct Bill {
    int matched=0,labels=0,changed=0,raw=0,owner=0,shape=0;
    int late=0,early=0,otherLabel=0,hiddenByRaw=0;
    void checkFrame(const pqbeam::eight::Reader& a,const pqbeam::time::Reader& dense,int f){
        using pqbeam::demand;
        const int64_t start=(200+f)*frame;
        demand(a.opening(f)==start&&dense.tick(f,0)==start);
        for(int i=0;i<sites;++i){
            const auto& first=dense.at(i,f,0);
            const auto& mid=dense.at(i,f,8);
            demand(a.label(i,f)==first.owner);
            ++labels;
            if(first.owner!=mid.owner){
                late+=!first.owner;early+=!mid.owner;
                otherLabel+=first.owner&&mid.owner;
                hiddenByRaw+=first.raw==mid.raw;
            }
        }
        for(int j=0;j<8;++j){
            const int phase=a.midpoint()?1:0;
            const int64_t tick=start+frame*(2*j+phase)/16;
            demand(a.tick(f,j)==tick&&a.index(f,tick)==j);
            const int k=dense.index(f,tick);
            demand(k==16*j+8*phase&&dense.tick(f,k)==tick);
            for(int i=0;i<sites;++i){
                const auto& x=a.at(i,f,j);
                if(!same(x,dense.at(i,f,k))){
                    std::cerr<<"eightMismatch tick="<<tick<<" xy="<<918+i/90<<","<<344+i%90<<'\n';
                    throw std::runtime_error("different source at same SDK tick");
                }
                ++matched;
                const auto& wrong=dense.at(i,f,k^8);
                changed+=!same(x,wrong);raw+=x.raw!=wrong.raw;
                owner+=x.owner!=wrong.owner;shape+=!field(x,wrong);
            }
        }
    }
    void report(const char* mode)const{
        pqbeam::demand(matched==2*8*sites&&labels==2*sites&&changed>0&&late+early+otherLabel>0);
        std::cout<<"eightAgainstClock arm="<<mode<<" exactRecords="<<matched<<" exactLabels="<<labels
            <<" otherPhaseChanged="<<changed<<" raw="<<raw<<" id="<<owner<<" field="<<shape
            <<" firstMidNewScreen="<<late<<" firstMidLostScreen="<<early
            <<" firstMidDifferentScreen="<<otherLabel<<" firstMidSameRawWrongLabel="<<hiddenByRaw<<'\n';
    }
};
}

int main(int argc,char** argv)try{
    using pqbeam::demand;
    demand(argc==4);
    const pqbeam::eight::Reader mid(argv[1]),left(argv[2]);
    if(!mid.midpoint()||left.midpoint())throw std::runtime_error("expected MID then LEFT");
    const pqbeam::time::Reader dense(argv[3]);
    Bill m,l;
    for(int f=0;f<2;++f){
        m.checkFrame(mid,dense,f);l.checkFrame(left,dense,f);
    }
    m.report("MID");l.report("LEFT");
    demand(m.changed==l.changed&&m.raw==l.raw&&m.owner==l.owner&&m.shape==l.shape);
    std::cout<<"PASS eightAgainstClock\n";
}catch(const std::exception& e){
    std::cerr<<"FAIL eightAgainstClock: "<<e.what()<<'\n';
    return 1;
}
