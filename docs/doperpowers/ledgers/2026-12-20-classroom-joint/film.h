#pragma once
#include "../../../../perf/pq_shot/transmission.h"

namespace room::film {
using pqfilm::Kind;
using pqfilm::Step;
namespace md=room::motion_detail;

// Same one-in-128 stratification as StockPair. Check the unfiltered
// address sequence BEFORE considering either method's eligibility.
inline Set addresses(){
    Set keys;
    uint32_t seed=15485863;
    for(uint32_t p=0;p<1920*1080;p+=128){
        seed=1664525u*seed+1013904223u;
        uint32_t at=p+(seed>>25);
        keys.emplace(at%1920,at/1920);
    }
    return keys;
}
inline link::Decoded decode(const Step& r){
    auto h=[&](int k){return double(std::bit_cast<_Float16>(r.raw[k]));};
    bool line=r.kind==Kind::Line;
    md::Line edge=line?md::Line{r.x,r.y,r.b}:md::Line{0,0,-1};
    return {{{h(0),h(1),h(2)},h(3),{h(4),h(5),h(6),h(7)}},
            edge,line?r.opacity:0.,line};
}

inline bool selected(const Step& s){
    double a=decode(s).screen.a;
    return s.certified||(a>0&&a<1)||s.kind==Kind::Line||s.kind==Kind::Complex||
           s.kind==Kind::Uncertain||(s.kind==Kind::Zero&&a<1);
}

// A correct total mass alone cannot detect two sides exchanged.
// Integrate |T - reduced T| over the source partition, separately
// from the projected visibility/lighting comparison.
struct Audit {
    size_t cells=0,unknown=0,zeroConflict=0,legacy=0;
    std::array<size_t,5> kinds{};
    double residual=0,relative=0,loss=0;
    bool visit(const Step& s){
        auto d=decode(s);
        auto a=d.screen.a;
        check(a>=0&&a<=1,"invalid packed alpha");
        ++kinds.at(size_t(s.kind));
        legacy+=s.certified;
        if(s.kind==Kind::Zero)check(s.scale==0,"nonzero hidden scale");
        bool uniform=s.kind==Kind::Uniform;
        if(uniform||d.cut)check(s.scale>0&&s.scale<=1,"invalid scale");
        if(d.cut)check(s.opacity>0&&s.opacity<=1&&std::isfinite(s.x+s.y+s.b)&&
                       (s.x!=0||s.y!=0),"invalid transmission line");
        bool conflict=s.kind==Kind::Zero&&a<1;
        zeroConflict+=conflict;
        if(s.cells.empty()){
            check(uniform||s.kind==Kind::Zero||s.kind==Kind::Uncertain,"missing cells");
            unknown+=s.kind==Kind::Uncertain;
        }else{
            double total=0,z=0,error=0;
            for(auto& c:s.cells){
                ++cells;
                check(c.t>=0&&c.t<=1,"invalid T");
                md::Ring q;
                for(auto p:c.polygon){
                    check(p.x>=-1e-12&&p.x<=1+1e-12&&p.y>=-1e-12&&p.y<=1+1e-12,
                          "cell vertex outside pixel");
                    q.push_back({p.x,p.y});
                }
                double m=md::area(q);
                check(m>0,"lost cell or reversed winding");
                total+=m;z+=m*c.t;
                if(d.cut){
                    md::Ring in,out;
                    md::divide(q,d.line,in,out);
                    error+=std::abs(md::area(in)*(c.t-s.scale*(1-s.opacity)))+
                           std::abs(md::area(out)*(c.t-s.scale));
                }else if(uniform||s.kind==Kind::Zero)error+=m*std::abs(c.t-s.scale);
            }
            loss=std::max(loss,std::abs(total-1));
            residual=std::max(residual,error);
            if(z>0)relative=std::max(relative,error/z);
            check(loss<1e-9&&error<1e-10,"area or transmission mismatch");
            check((!d.cut&&!uniform)||z>0,"lost positive transmission");
        }
        return selected(s);
    }
    void print(size_t retained)const{
        std::cout<<"filmAudit sampled="<<pqfilm::detail::count<<" kept="<<retained
                 <<" legacy="<<legacy<<" zero="<<kinds[0]<<" uniform="<<kinds[1]
                 <<" line="<<kinds[2]<<" complex="<<kinds[3]<<" uncertain="<<kinds[4]
                 <<" missing="<<unknown<<" zeroConflict="<<zeroConflict<<" cells="<<cells
                 <<" partition="<<loss<<" transmissionL1="<<residual<<" relative="<<relative<<'\n';
    }
};

class Pair {
    std::vector<std::array<Step,16>> histories;
public:
    std::vector<Pixel> sites;
    int first=-1;
    explicit Pair(const char* path,bool retainAll=false){
        namespace io=pqfilm::detail;
        std::ifstream in(path,std::ios::binary);
        uint32_t version=0,n=0;
        io::field(in,version);io::field(in,first);io::field(in,n);
        auto keys=addresses();
        check(version==io::magic&&(first==200||first==535)&&n==keys.size(),"film header");
        Audit audit;
        for(auto key:keys){
            pqfilm::Site item{};
            io::row(in,item);
            check(key==Pixel{item.x,item.y},"changed film selection");
            bool keep=false;
            for(auto& r:item.steps)keep|=audit.visit(r);
            if(!keep&&!retainAll)continue;
            histories.push_back(std::move(item.steps));
            sites.push_back(key);
        }
        check(in.peek()==EOF&&!in.bad(),"trailing film records");
        audit.print(sites.size());
    }
    const Step& step(size_t i,int f,int j)const{
        check(f>=0&&f<2&&j>=0&&j<8,"film index");
        return histories.at(i)[8*f+j];
    }
    link::Decoded read(size_t i,int f,int j)const{return decode(step(i,f,j));}
};
} // namespace room::film
