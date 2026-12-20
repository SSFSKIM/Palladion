#pragma once
// Private analytical I4 discriminator, after classroom/motion.h.
// NovaZeeke's Japanese Classroom via Benedikt Bitterli (CC BY 3.0);
// keep the conversion notice at 01fd2283d:perf/c11/library/classroom/LICENSE.txt.
namespace room::ink {
struct State {
    V o{}; // premultiplied, encoded
    double a=0;
    std::array<double,4> b{};
    bool operator==(const State& r)const{
        return o.x==r.o.x&&o.y==r.o.y&&o.z==r.o.z&&a==r.a&&b==r.b;
    }
};
inline State state(V rgb,double opacity,double coverage,unsigned mask){
    check(opacity>=0&&opacity<=1&&coverage>=0&&coverage<=1&&mask<16,"invalid ink");
    State s;
    s.a=opacity*coverage;
    s.o=rgb*s.a;
    for(int i=0;i<4;++i)if(mask&(1u<<i))s.b[i]=opacity;
    return s;
}
struct Value {
    V base{},edit{}; // continuous display codes
    V effect()const{return edit-base;}
    V bytes()const{return motion_detail::rounded(edit)-motion_detail::rounded(base);}
};
struct RunBill {
    long pixels=0,steps=0,runs=0,opaque=0,views=0,fallback=0,sliver=0;
    long clear=0,comparisons=0,points=0;
    void print(const char* label)const{
        check(steps==8*pixels&&comparisons==7*pixels&&runs>=pixels&&runs<=steps&&
              views+opaque<=runs&&opaque+clear<=runs&&sliver<=fallback&&fallback<=points,
              "ink work accounting");
        std::cout<<"inkRuns "<<label<<" pixels="<<pixels<<" steps="<<steps
                 <<" comparisons="<<comparisons<<" runs="<<runs<<" clear="<<clear
                 <<" opaque="<<opaque<<" skyOnly="<<runs-opaque-views
                 <<" baseViews="<<views<<" editViews="<<views<<" points="<<points
                 <<" fallback="<<fallback<<" sliver="<<sliver<<'\n';
    }
};

// Point transfer, including the all-covered case even when the overlay
// itself is opaque. Its fallback becomes visible only for a < 1.
inline Light point(const State& s,const std::array<Light,4>& samples,RunBill& bill){
    ++bill.points;
    double q=0;
    for(double b:s.b)q+=1-b;
    if(q==0){++bill.fallback;bill.sliver+=s.a<1;}
    Light unit;
    for(int i=0;i<4;++i)unit.add(samples[i],q==0?.25:(1-s.b[i])/q);
    return unit;
}

// Integral is over the transmitted part of the pixel, not just its
// scene-covered part. Sky has zero Light, but its area belongs in z.
inline Light condition(const State& s,const Light& integral,double z){
    check(z>=0&&std::abs(z-(1-s.a))<1e-9,"ink transmission disagrees with coverage");
    if(s.a==1)return {};
    check(z>0,"lost visible sliver");
    Light unit;
    unit.add(integral,1/z);
    return unit;
}

namespace transfer_detail {
inline V saturate(V v){
    return lighting::each(v,[](double x){return std::clamp(x,0.,1.);});
}
inline V encode(V v){
    return lighting::each(v,[](double x){
        return x<=.0031308?12.92*x:1.055*std::pow(x,1/2.4)-.055;
    });
}
inline V decode(V v){
    return lighting::each(v,[](double x){
        return x<=.04045?x/12.92:std::pow((x+.055)/1.055,2.4);
    });
}
inline V sky(){
    static const V value=decode({.64f,.78f,1});
    return value;
}
inline V film(V v){
    static const lighting::AgX view;
    return saturate(view.apply(v));
}
inline V over(const State& s,V backdrop){
    if(s.a==0)return backdrop;
    if(s.a==1)return decode(s.o);
    return decode(s.o+encode(backdrop)*(1-s.a));
}
inline V codes(V v){
    check(std::isfinite(dot2(v)),"invalid ink result");
    return encode(saturate(v))*255;
}
inline double weight(double a){
    check(a>=-1e-8&&a<=1+1e-8,"invalid ink scene weight");
    return std::clamp(a,0.,1.);
}
} // namespace transfer_detail

// One open maximal consecutive run. O is implicit: the only
// display-linear backdrop here is the constant classroom sky.
struct Runs {
    State open{};
    int count=0,n=0;
    double w=0;
    V base{},edit{},closedBase{},closedEdit{};
    void close(RunBill& bill){
        namespace t=transfer_detail;
        ++bill.runs;
        bill.opaque+=open.a==1;bill.clear+=open.a==0;
        bill.views+=open.a!=1&&w>0;
        auto resolve=[&](V sum){
            if(open.a==1)return t::decode(open.o);
            V b=t::sky()*(1-w/count);
            if(w>0)b+=t::film(sum/w)*(w/count);
            return t::over(open,b);
        };
        closedBase+=resolve(base)*(count/8.);
        closedEdit+=resolve(edit)*(count/8.);
        count=0;w=0;base={};edit={};
    }
    void add(const State& s,const Light& x,RunBill& bill){
        check(n<8,"too many ink steps");
        if(count){
            ++bill.comparisons;
            if(!(s==open))close(bill);
        }
        if(!count)open=s;
        if(s.a!=1){
            w+=transfer_detail::weight(x.alpha);
            base+=x.base;edit+=x.edit;
        }
        ++count;++n;++bill.steps;
    }
    Value finish(RunBill& bill){
        check(n==8&&count>0,"incomplete or closed ink runs");
        close(bill);++bill.pixels;
        return {transfer_detail::codes(closedBase),transfer_detail::codes(closedEdit)};
    }
};

// Offline control. Find boundaries from the end. Sum explicit sky
// and scene terms per step, not by subtraction from a run length.
// No use of Runs, State::operator== or the streaming over operation.
inline Value batch(const std::array<State,8>& states,const std::array<Light,8>& rows,RunBill& bill){
    namespace t=transfer_detail;
    V original{},revised{};
    ++bill.pixels;bill.steps+=8;
    for(int end=8;end>0;){
        int first=end-1;
        const auto& s=states[first];
        while(first>0){
            ++bill.comparisons;
            auto& prev=states[first-1];
            if(prev.a!=s.a||peak(prev.o-s.o)!=0||prev.b!=s.b)break;
            --first;
        }
        ++bill.runs;bill.opaque+=s.a==1;bill.clear+=s.a==0;
        double length=end-first;
        V skySum{},base{},edit{};
        double total=0;
        if(s.a<1)for(int i=first;i<end;++i){
            auto& x=rows[i];
            double a=t::weight(x.alpha);
            skySum+=t::sky()*(1-a);total+=a;
            base+=x.base;edit+=x.edit;
        }
        bill.views+=total>0;
        auto channel=[&](V sum){
            V b=skySum;
            if(total>0)b+=t::film(sum/total)*total;
            b=b/length;
            if(s.a==0)return b;
            if(s.a==1)return t::decode(s.o);
            return t::decode((1-s.a)*t::encode(b)+s.o);
        };
        original+=channel(base)*length;revised+=channel(edit)*length;
        end=first;
    }
    return {t::codes(original/8),t::codes(revised/8)};
}

inline void controls(){
    namespace t=transfer_detail;
    V white{1,1,1},ink{.125,.75,.9375};
    auto half=state(white,1,.5,3);
    auto code=[&](double backdrop){
        return motion_detail::rounded(t::codes(t::over(half,white*backdrop))).x;
    };
    check(code(0)==128&&code(1)==255&&code(.5)==221,"wrong encoded white edge");

    Light dark{},bright{};
    dark.alpha=bright.alpha=1;
    bright.base=white*4;bright.edit=white*2;bright.target=1;
    std::array<Light,4> lanes{bright,bright,dark,dark};
    RunBill points;
    auto partial=point(state(ink,.5,.5,3),lanes,points);
    auto sliver=state(ink,1,1-1./4096,15);
    auto lost=point(sliver,lanes,points);
    Light tiny;
    tiny.add(dark,1./4096);
    auto kept=condition(sliver,tiny,1./4096);
    check(point(half,lanes,points).target==0&&point(state(white,1,.5,12),lanes,points).target==1&&
          std::abs(partial.target-1./3)<1e-14&&lost.target==.5&&kept.target==0&&kept.alpha==1&&
          points.fallback==1&&points.sliver==1,"incorrect point or sliver transfer");

    std::array<State,8> s{};
    std::array<Light,8> x{};
    Runs stream;
    RunBill work,offline,bad;
    for(int i=0;i<8;++i){
        // A B A: only b changes. The returning A has a very different
        // scene radiance. Sorting states before resolving is not legal.
        s[i]=state(ink,1,.5,i<2||i>=6?3:12);
        x[i]=i<2?dark:i>=6?bright:Light{};
        stream.add(s[i],x[i],work);
    }
    auto good=stream.finish(work),ref=batch(s,x,offline);
    check(work.runs==3&&work.views==2&&offline.runs==3&&
          peak(good.base-ref.base)<1e-10&&peak(good.edit-ref.edit)<1e-10,
          "ink maximal runs or sky transfer");
    for(int i=0;i<2;++i){std::swap(s[2+i],s[6+i]);std::swap(x[2+i],x[6+i]);}
    auto wrong=batch(s,x,bad);
    double gap=peak(good.base-wrong.base);
    check(bad.runs==2&&gap>1,"nonconsecutive pooling negative lost");

    // In a mixed sky run, tone map only scene radiance; the other
    // half of the backdrop stays display-linear.
    Runs held,hidden,mixed;
    RunBill still,cover,sky;
    for(int i=0;i<8;++i){
        held.add({},i<4?dark:bright,still);
        hidden.add(state(ink,1,1,15),i<4?bright:Light{},cover);
        mixed.add({},i<4?bright:Light{},sky);
    }
    auto h=held.finish(still),o=hidden.finish(cover),m=mixed.finish(sky);
    check(still.views==1&&peak(h.base-display(white*2))<1e-10&&
          peak(h.edit-display(white))<1e-10&&cover.views==0&&cover.opaque==1&&
          sky.views==1&&peak(m.edit-display(white,.5))<1e-10&&
          peak(o.base-ink*255)<1e-10&&peak(o.effect())==0,"clear or opaque run failed");
    std::cout<<"inkControl nonconsecutivePeak="<<gap<<" sliverPoint="<<lost.target
             <<" sliverArea="<<kept.target<<" streamBytes="<<sizeof(Runs)<<'\n';
}
} // namespace room::ink
