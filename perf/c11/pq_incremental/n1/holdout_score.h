#pragma once
// Private full-frame holdout. Score finished RGB in P6 order, not
// premultiplied samples, input masks or individual shutter events.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace pqhold {
using RGB=std::array<double,3>;

namespace score_detail {
using Bytes=std::array<std::uint8_t,3>;
inline void require(bool ok,const char* reason){
    if(!ok)throw std::runtime_error(reason);
}
inline Bytes p6(const RGB& v){
    Bytes out{};
    for(int k=0;k<3;++k){
        require(v[k]>=0&&v[k]<=255,"holdout expects finite display RGB codes");
        // no_view_fold::picture adds the half unit in float, too.
        out[k]=std::uint8_t(std::floor(float(v[k])+.5f));
    }
    return out;
}

struct Delta {
    RGB code{};
    std::array<int,3> byte{};
    Delta operator-(const Delta& b)const{
        Delta d;
        for(int k=0;k<3;++k){
            d.code[k]=code[k]-b.code[k];
            d.byte[k]=byte[k]-b.byte[k];
        }
        return d;
    }
};
struct Stat {
    long n=0,different=0,over1=0;
    double sse=0,byteSse=0,peak=0;
    int bytePeak=0,x=0,y=0,channel=0,bx=0,by=0,bchannel=0;
    void add(int i,int j,const Delta& d){
        ++n;
        int high=0;
        for(int k=0;k<3;++k){
            double v=d.code[k];
            int b=d.byte[k];
            sse+=v*v;byteSse+=b*b;
            high=std::max(high,std::abs(b));
            if(std::abs(v)>std::abs(peak)){peak=v;x=i;y=j;channel=k;}
            if(std::abs(b)>std::abs(bytePeak)){bytePeak=b;bx=i;by=j;bchannel=k;}
        }
        different+=high!=0;over1+=high>1;
    }
    void print(const char* label,const char* field,const char* subset)const{
        auto& o=std::cout;
        o<<"holdScore "<<label<<" "<<field<<" "<<subset<<" n="<<n;
        if(n)o<<" sse="<<sse<<" rms="<<std::sqrt(sse/(3*n))
              <<" peak="<<std::abs(peak)<<" signed="<<peak<<" at="<<x<<","<<y<<","<<"RGB"[channel]
              <<" different="<<different<<" over1="<<over1<<" rmsByte="<<std::sqrt(byteSse/(3*n))
              <<" signedByte="<<bytePeak<<" atByte="<<bx<<","<<by<<","<<"RGB"[bchannel];
        o<<'\n';
    }
};
struct Field {
    Stat all,dx,dy,still,moving;
    void print(const char* label,const char* name,int w,int h)const{
        require(all.n==w*h&&dx.n==(w-1)*h&&dy.n==w*(h-1)&&
                still.n+moving.n==all.n,"holdout population");
        all.print(label,name,"full");dx.print(label,name,"dx");dy.print(label,name,"dy");
        still.print(label,name,"static");moving.print(label,name,"dynamic");
    }
};

struct Sample {
    Bytes ref{},test{};
    Delta error{};
    Sample()=default;
    Sample(const RGB& a,const RGB& b):ref(p6(b)),test(p6(a)){
        for(int k=0;k<3;++k){
            error.code[k]=a[k]-b[k];
            error.byte[k]=int(test[k])-ref[k];
        }
    }
};
struct Site {
    Sample a,b;
    Delta delta(int k)const{return k==0?a.error:k==1?b.error:b.error-a.error;}
};

// A strict local maximum or minimum across two opposite neighbours.
// Select the strongest signed contrast once per interior centre, not
// once per channel, direction or neighbour. Negative means a trough.
inline int prominence(int l,int c,int r){
    return std::max(0,c-std::max(l,r))-std::max(0,std::min(l,r)-c);
}
struct Ridge {
    long count=0,lost=0,halved=0,background=0,newPeak=0;
    void add(int a,int b,bool blank,int limit){
        // a is the reference extremum, b the response on its own
        // axis and channel. The reverse probe gets a separate count.
        if(std::abs(a)<limit)return;
        ++count;
        int response=a>0?b:-b;
        lost+=response<=0;
        halved+=2*response<=std::abs(a);
        background+=blank;
    }
    void print(const char* label,int endpoint,int limit)const{
        std::cout<<"holdRidge "<<label<<" f="<<endpoint<<" min="<<limit
                 <<" ref="<<count<<" lost="<<lost<<" atMostHalf="<<halved
                 <<" centerAtBackground="<<background<<" new="<<newPeak<<'\n';
    }
};
struct Features {
    Ridge any,strong;
    long interior=0;
    void observe(const Sample& c,const Sample& l,const Sample& r,
                 const Sample& u,const Sample& d,Bytes bg){
        ++interior;
        int ref=0,response=0,test=0,reverse=0;
        auto axis=[&](const Sample& a,const Sample& b){
            for(int k=0;k<3;++k){
                int x=prominence(a.ref[k],c.ref[k],b.ref[k]);
                int y=prominence(a.test[k],c.test[k],b.test[k]);
                if(std::abs(x)>std::abs(ref)){ref=x;response=y;}
                if(std::abs(y)>std::abs(test)){test=y;reverse=x;}
            }
        };
        axis(l,r);axis(u,d);
        bool blank=c.test==bg&&c.ref!=bg;
        any.add(ref,response,blank,1);strong.add(ref,response,blank,16);
        any.newPeak+=test!=0&&test*reverse<=0;
        strong.newPeak+=std::abs(test)>=16&&test*reverse<=0;
    }
};

template<int W,int H>
struct Panel {
    static_assert(W>=3&&H>=3);
    std::vector<Site> rows=std::vector<Site>(3*W);
    Field field[3];
    Features feature[2];
    long seen=0,missed=0,spurious=0,both=0;
    Bytes bg{};
    const Site& at(int x,int y)const{return rows[(y%3)*W+x];}

    void add(int x,int y,const RGB& candidate0,const RGB& candidate1,
             const RGB& reference0,const RGB& reference1,const RGB& background){
        require(seen<W*H&&x==seen%W&&y==seen/W,"holdout order or duplicate");
        auto clear=p6(background);
        if(!seen)bg=clear;
        require(bg==clear,"holdout background changed");
        auto& p=rows[(y%3)*W+x];
        p={Sample(candidate0,reference0),Sample(candidate1,reference1)};
        ++seen;
        bool moving=p.a.ref!=p.b.ref,changed=p.a.test!=p.b.test;
        missed+=moving&&!changed;spurious+=!moving&&changed;both+=moving&&changed;
        for(int k=0;k<3;++k){
            auto d=p.delta(k);
            auto& s=field[k];
            s.all.add(x,y,d);
            (moving?s.moving:s.still).add(x,y,d);
            if(x)s.dx.add(x-1,y,d-at(x-1,y).delta(k));
            if(y)s.dy.add(x,y-1,d-at(x,y-1).delta(k));
        }
        if(x>=1&&x<W-1&&y>=2){
            const auto& c=at(x,y-1);
            const auto& l=at(x-1,y-1);const auto& r=at(x+1,y-1);
            const auto& u=at(x,y-2);
            feature[0].observe(c.a,l.a,r.a,u.a,p.a,bg);
            feature[1].observe(c.b,l.b,r.b,u.b,p.b,bg);
        }
    }
    void validate()const{
        require(seen==W*H&&field[2].moving.n==both+missed&&
                field[2].still.different==spurious,"incomplete holdout pair");
        for(auto& f:feature)require(f.interior==(W-2)*(H-2),"ridge centres lost");
    }
    void finish(const char* label)const{
        validate();
        auto precision=std::cout.precision();
        std::cout<<std::setprecision(15)<<"holdMotion "<<label<<" pixels="<<seen
                 <<" refDynamic="<<both+missed<<" testDynamic="<<both+spurious
                 <<" both="<<both<<" missing="<<missed<<" false="<<spurious
                 <<" staticBoth="<<seen-both-missed-spurious
                 <<" scoreBytes="<<sizeof(*this)+rows.capacity()*sizeof(Site)<<'\n';
        field[0].print(label,"first",W,H);field[1].print(label,"second",W,H);
        field[2].print(label,"jump",W,H);
        for(int k=0;k<2;++k){
            feature[k].any.print(label,k,1);feature[k].strong.print(label,k,16);
        }
        std::cout.precision(precision);
    }
};
} // namespace score_detail

using Score=score_detail::Panel<1920,1080>;

inline void scoreControls(){
    using score_detail::Panel;
    using score_detail::require;
    require(score_detail::p6({std::nextafter(.5f,0.f),0,255})[0]==1,"P6 float tie");
    auto rejects=[](auto fn){
        try{fn();}catch(const std::runtime_error&){return true;}
        return false;
    };
    // A red hairline disappears in reference; a blue one is invented
    // in the second candidate. Both run through the row-ring wrap.
    Panel<5,4> s;
    RGB red{16,0,0},blue{0,0,32},black{};
    require(rejects([&]{s.add(1,0,black,black,black,black,black);})&&
            rejects([&]{s.validate();}),"bad panel accepted");
    for(int y=0;y<4;++y)for(int x=0;x<5;++x)
        s.add(x,y,black,x==3?blue:black,x==1?red:black,black,black);
    s.validate();
    auto& j=s.field[2];
    require(s.missed==4&&s.spurious==4&&s.both==0&&j.all.different==8&&
            j.all.peak==32&&j.all.channel==2&&j.all.x==3&&j.all.y==0&&
            j.all.sse==5120&&j.dx.n==16&&j.dx.sse==10240&&j.dy.n==15&&j.dy.sse==0&&
            s.feature[0].strong.lost==2&&s.feature[0].strong.background==2&&
            s.feature[1].strong.newPeak==2,"lost ridge, jump sign or neighbour");
    // The central dark line persists at half contrast. A constant
    // sub-code bias crosses a byte boundary but cancels across frames.
    Panel<3,3> t;
    RGB base{80,80,80},test{80,64,80},ref{80,48,80};
    for(int y=0;y<3;++y)for(int x=0;x<3;++x){
        auto a=y==1?test:base,b=y==1?ref:base;
        a[0]=80.5;b[0]=80.49;
        t.add(x,y,a,a,b,b,base);
    }
    t.validate();
    auto& ridge=t.feature[0].strong;
    require(ridge.count==1&&ridge.halved==1&&!ridge.lost&&t.field[0].all.different==9&&
            t.field[0].all.over1==3&&!t.field[2].all.different&&!t.field[2].all.sse,
            "trough, rounding or held-pair drift");
    std::cout<<"holdScoreControls order=1 partial=1 wrap=1 motion=1 ridge=1 trough=1 held=1 rounding=1\n";
}
} // namespace pqhold
