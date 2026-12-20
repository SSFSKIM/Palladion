// Private one-pixel CPU packet; include after film.h and interface.h.
// Only the sender sees the CCW Screen partition. The decoded signed
// fans use the common origin, raw T, and no external sample or palette.
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <span>
#include <stdexcept>
#include <vector>

namespace room::boundary {
namespace jumps {
using U=std::uint32_t;
using F=long double;
inline void need(bool ok) {
    if(!ok)throw std::runtime_error("invalid transmission boundary");
}
inline bool same(P a,P b){return a.x==b.x&&a.y==b.y;}
inline bool less(P a,P b){return a.x<b.x||(a.x==b.x&&a.y<b.y);}
inline bool unit(double x){return x>=0&&x<=1;}

// Sign of x*v-y*u. The rounded products are monotone. On ties
// compare their exact residuals; never drop a near-radial positive fan.
inline int turn(F x,F y,F u,F v){
    F a=x*v,b=y*u;
    if(a==b){
        if(a==0&&(!x||!v)&&(!y||!u))return 0;
        constexpr F eps=std::numeric_limits<F>::epsilon();
        need(std::abs(a)>std::numeric_limits<F>::min()/(eps*eps));
        a=std::fma(x,v,-a);
        b=std::fma(y,u,-b);
    }
    return (a>b)-(a<b);
}
inline F residual(F x,F y,F diff){
    const F z=x-diff;
    return (x-(diff+z))+(z-y);
}
struct Carrier {
    P a,b;
    int sign;
    bool contains(P p) const {
        if(same(a,p)||same(b,p))return true;
        if(a.x==b.x)return p.x==a.x;
        if(a.y==b.y)return p.y==a.y;
        const F x=F(b.x)-a.x,y=F(b.y)-a.y,u=F(p.x)-a.x,v=F(p.y)-a.y;
        // A failed exact test merely forgoes this merge. In particular
        // do not snap a second endpoint to another face's line.
        return !residual(b.x,a.x,x)&&!residual(b.y,a.y,y)&&
               !residual(p.x,a.x,u)&&!residual(p.y,a.y,v)&&!turn(x,y,u,v);
    }
};
struct Event {
    P p;
    double level;
    size_t carrier;
    bool left,enter;
};

struct Work {
    size_t cells=0,vertices=0,zero=0,radial=0,carriers=0,probes=0,events=0,sorts=0;
    size_t intervals=0,cancelled=0,merged=0,corrections=0,edges=0;
    size_t references=0,scalars=0,search=0,packet=0,source=0,peak=0;
};

// Bounded repeat table. 5-bit point token: 0..15 prior point,
// 16..24 independent 0/1/literal coordinates. 5-bit magnitude token:
// 0..15 prior magnitude, 16 unit, 17 literal. Zero-weight terms are
// never transmitted. No coordinate quantization, tolerance or ordering
// by approximate slope. Table state expires after this packet.
struct Book {
    P points[16];
    double values[16];
    size_t np=0,nv=0;
    static U kind(double d){return d==0?0:d==1?1:2;}
    U point(P p,Work& w){
        for(U i=0;i<16&&i<np;++i){
            ++w.search;
            if(same(p,points[i])){++w.references;return i;}
        }
        points[np++%16]=p;
        return 16+3*kind(p.x)+kind(p.y);
    }
    U magnitude(double v,Work& w){
        if(v==1)return 16;
        for(U i=0;i<16&&i<nv;++i){
            ++w.search;
            if(values[i]==v){++w.references;return i;}
        }
        values[nv++%16]=v;
        return 17;
    }
};

struct Reader {
    std::span<const uint8_t> data;
    Book book;
    uint64_t get(U n){
        need(data.size()>=n);
        uint64_t v=0;
        for(U i=0;i<n;++i)v|=uint64_t(data[i])<<(8*i);
        data=data.subspan(n);
        return v;
    }
    double literal(){return std::bit_cast<double>(get(8));}
    double coord(U k){return k<2?double(k):literal();}
    P point(U code){
        if(code<16){need(code<book.np);return book.points[code];}
        need(code<=24);
        const U kind=code-16;
        const P p{coord(kind/3),coord(kind%3)};
        need(unit(p.x)&&unit(p.y));
        book.points[book.np++%16]=p;
        return p;
    }
    double magnitude(U code){
        if(code<16){need(code<book.nv);return book.values[code];}
        if(code==16)return 1;
        need(code==17);
        const double v=literal();
        need(v>0&&v<=1);
        book.values[book.nv++%16]=v;
        return v;
    }
};
} // namespace jumps

class Wire {
    friend struct WireBill;
    using U=jumps::U;
    jumps::Work w{};
    std::vector<uint8_t> bytes;

    void put(uint64_t v,U n){
        for(U i=0;i<n;++i)bytes.push_back(uint8_t(v>>(8*i)));
    }
    void literal(double x){put(std::bit_cast<uint64_t>(x),8);++w.scalars;}
    void coords(U code,P p){
        if(code<16)return;
        if((code-16)/3==2)literal(p.x);
        if((code-16)%3==2)literal(p.y);
    }
    void emit(jumps::Book& book,P a,P b,double weight){
        using namespace jumps;
        need(weight!=0&&std::abs(weight)<=1);
        const U i=book.point(a,w);
        const U j=book.point(b,w);
        const U m=book.magnitude(std::abs(weight),w);
        put(i|(j<<5)|(m<<10)|(weight<0?0x8000u:0u),2);
        coords(i,a);coords(j,b);
        if(m==17)literal(std::abs(weight));
        ++w.edges;
    }
    void jump(jumps::Book& book,P a,P b,int sign,double left,double right){
        if(sign<0){std::swap(a,b);std::swap(left,right);}
        // TwoDiff: if a single rounded difference would lose part
        // of either level, retain its exact signed remainder as well.
        const double delta=left-right,z=left-delta;
        const double tail=(left-(delta+z))+(z-right);
        emit(book,a,b,delta);
        if(tail!=0){++w.corrections;emit(book,a,b,tail);}
    }
 public:
    void send(const pqfilm::Step& step){
        using namespace jumps;
        need(!step.cells.empty());
        w={};
        bytes.clear();
        put(0,4);
        std::vector<Carrier> lines;
        std::vector<Event> events;
        w.cells=step.cells.size();
        w.source=8; // cell count + (T, vertex count, binary64 pairs)
        for(const auto& c:step.cells){
            const auto n=c.polygon.size();
            need(n>=3&&unit(c.t));
            w.vertices+=n;
            w.source+=16+16*n;
            if(!c.t){++w.zero;continue;}
            for(size_t i=0;i<n;++i){
                const auto& p=c.polygon[i];
                const auto& q=c.polygon[(i+1)%n];
                P a{p.x,p.y},b{q.x,q.y};
                need(unit(a.x)&&unit(a.y)&&unit(b.x)&&unit(b.y));
                const bool forward=less(a,b);
                if(!forward)std::swap(a,b);
                const int sign=turn(a.x,a.y,b.x,b.y);
                if(!sign){++w.radial;continue;}
                size_t group=0;
                for(;group<lines.size();++group){
                    ++w.probes;
                    const auto& l=lines[group];
                    if(l.sign==sign&&l.contains(a)&&l.contains(b))break;
                }
                if(group==lines.size())lines.push_back({a,b,sign});
                events.push_back({a,c.t,group,forward,true});
                events.push_back({b,c.t,group,forward,false});
            }
        }
        w.carriers=lines.size();
        w.events=events.size();
        std::sort(events.begin(),events.end(),[&](const Event& a,const Event& b){
            ++w.sorts;
            if(a.carrier!=b.carrier)return a.carrier<b.carrier;
            if(!same(a.p,b.p))return less(a.p,b.p);
            return a.enter<b.enter; // exit before replacement at a common endpoint
        });
        Book book;
        for(size_t i=0;i<events.size();){
            const size_t group=events[i].carrier;
            double left=0,right=0;
            P start=events[i].p;
            do{
                const P p=events[i].p;
                const double oldLeft=left,oldRight=right;
                do{
                    const auto& change=events[i++];
                    double& active=change.left?left:right;
                    need(active==(change.enter?0:change.level));
                    active=change.enter?change.level:0;
                }while(i<events.size()&&events[i].carrier==group&&same(events[i].p,p));
                if(oldLeft==left&&oldRight==right){++w.merged;continue;}
                if(!same(start,p)){
                    ++w.intervals;
                    if(oldLeft==oldRight)++w.cancelled;
                    else jump(book,start,p,lines[group].sign,oldLeft,oldRight);
                }
                start=p;
            }while(i<events.size()&&events[i].carrier==group);
            need(!left&&!right);
        }
        need(w.edges<=UINT32_MAX);
        for(U i=0;i<4;++i)bytes[i]=uint8_t(w.edges>>(8*i));
        w.packet=bytes.size();
        need(w.packet==4+2*w.edges+8*w.scalars);
        w.peak=sizeof(*this)+sizeof(book)+bytes.capacity()+lines.capacity()*sizeof(Carrier)
              +events.capacity()*sizeof(Event);
    }

    // No retained geometry: decode from the bytes alone.
    std::span<const uint8_t> packet() const {return bytes;}
    static Edges decode(std::span<const uint8_t> data){
        using namespace jumps;
        Reader in{data,{}};
        const auto n=in.get(4);
        need(n<=in.data.size()/2);
        Edges out;
        out.reserve(n);
        for(size_t i=0;i<n;++i){
            const U code=U(in.get(2));
            const P a=in.point(code&31);
            const P b=in.point((code>>5)&31);
            const double value=in.magnitude((code>>10)&31);
            out.push_back({a,b,code&0x8000?-value:value});
        }
        need(in.data.empty());
        return out;
    }
    Edges read() const {return decode(packet());}
};

struct WireBill {
    jumps::Work total{};
    size_t calls=0,largest=0,decoded=0,losses=0;
    void add(const Wire& wire){
        const auto& x=wire.w;
        ++calls;
        total.cells+=x.cells;total.vertices+=x.vertices;total.zero+=x.zero;
        total.radial+=x.radial;total.carriers+=x.carriers;total.probes+=x.probes;
        total.events+=x.events;total.sorts+=x.sorts;total.intervals+=x.intervals;
        total.cancelled+=x.cancelled;total.merged+=x.merged;total.corrections+=x.corrections;
        total.edges+=x.edges;total.references+=x.references;total.scalars+=x.scalars;
        total.search+=x.search;total.packet+=x.packet;total.source+=x.source;
        total.peak=std::max(total.peak,x.peak);
        largest=std::max(largest,x.packet);
        decoded=std::max(decoded,x.edges*sizeof(Edge));
        losses+=x.packet>=x.source;
    }
    void print() const {
        const auto& x=total;
        std::cout<<"boundaryWire calls="<<calls<<" cells="<<x.cells<<" vertices="<<x.vertices
                 <<" zero_cells="<<x.zero<<" radial="<<x.radial<<" carriers="<<x.carriers
                 <<" carrier_tests="<<x.probes<<" events="<<x.events<<" sort_tests="<<x.sorts
                 <<" intervals="<<x.intervals<<" cancelled="<<x.cancelled<<" merged="<<x.merged
                 <<" corrections="<<x.corrections<<" edges="<<x.edges<<" refs="<<x.references
                 <<" literals="<<x.scalars<<" table_tests="<<x.search<<" cells_B="<<x.source
                 <<" expanded_B="<<x.edges*sizeof(Edge)<<" wire_B="<<x.packet
                 <<" max_packet_B="<<largest<<" nonwins="<<losses<<" sender_peak_B="<<x.peak
                 <<" decoder_B="<<sizeof(jumps::Reader)<<" max_decoded_B="<<decoded<<'\n';
    }
};
} // namespace room::boundary
