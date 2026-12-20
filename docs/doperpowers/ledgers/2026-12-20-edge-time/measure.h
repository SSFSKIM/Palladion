#pragma once
namespace tempo {
using Pixel=axis::Pixel;
enum Arm { Lane, One, Single, Held, Sweep, Count };
constexpr const char* names[Count]={"fixed","one","single","held","sweep"};

struct Row {
    bool active=false,internal=false;
    Changes refined{},coarse{};
    std::array<V,Count> rgb{};
    std::array<Mass,Count> mass{};
    V truth{};
    Mass goal{};
};
using Rows=std::map<Pixel,Row>;

struct Metrics {
    struct Score {
        double sq=0,high=0,loss=0,top=0,ground=0,delta=0,flash=0;
        int improved=0,worse=0,bytes=0;
        Pixel worst{},harm{};
    };
    std::array<Score,Count> arm{};
    int n=0,pairs=0;
    void add(Pixel p,const Row& r,const Row* prev=nullptr) {
        ++n;
        if (prev) ++pairs;
        double base=peak(r.rgb[One]-r.truth);
        for (int i=0;i<Count;++i) {
            auto& v=arm[i];
            V err=r.rgb[i]-r.truth;
            double high=peak(err);
            v.sq+=dot2(err);
            if (high>v.high) {v.high=high;v.worst=p;}
            if (high-base>v.loss) {v.loss=high-base;v.harm=p;}
            v.improved+=high+1e-6<base;
            v.worse+=high>base+1e-6;
            v.bytes+=barlight::bytePeak(r.rgb[i],r.truth)>1;
            if (prev) {
                V d=err-(prev->rgb[i]-prev->truth);
                v.delta+=dot2(d);
                v.flash=std::max(v.flash,peak(d));
            } else {
                v.top+=sq(r.mass[i].top-r.goal.top);
                v.ground+=sq(r.mass[i].ground-r.goal.ground);
            }
        }
    }
    double rms(int i) const {return std::sqrt(arm[i].sq/(3*n));}
    double jump(int i) const {return std::sqrt(arm[i].delta/(3*pairs));}
    void print(const char* name) const {
        std::cout<<name<<" n="<<n<<" pairs="<<pairs<<"\n";
        if (!n) return;
        for (int i=0;i<Count;++i) {
            const auto& v=arm[i];
            std::cout<<names[i];
            if (pairs) {
                std::cout<<" jump="<<jump(i)<<" flash="<<v.flash;
            } else {
                std::cout<<" rms="<<rms(i)<<" peak="<<v.high<<"@"<<v.worst.first<<","<<v.worst.second
                         <<" byteOver1="<<v.bytes<<" better="<<v.improved<<" worse="<<v.worse
                         <<" loss="<<v.loss<<"@"<<v.harm.first<<","<<v.harm.second
                         <<" topRms="<<std::sqrt(v.top/n)<<" floorRms="<<std::sqrt(v.ground/n);
            }
            std::cout<<"\n";
        }
    }
};

struct Decisions {
    int invalid=0,unlit=0,absorbed=0;
    double high=0;
    Mass apply(Mass m,Mass original) {
        double dark=1-m.top-m.ground;
        if (!(m.top>=-1e-9 && m.ground>=-1e-9 && dark>=-1e-9)) {
            ++invalid;
            return original;
        }
        m.top=std::clamp(m.top,0.,1.);
        m.ground=std::clamp(m.ground,0.,1.-m.top);
        // Never add a shade. Fold an unresolved sliver into the existing
        // dark material only up to 1/1024; otherwise keep the original arm.
        double missing=0;
        if (original.top<=barlight::eps) {missing+=m.top;m.top=0;}
        if (original.ground<=barlight::eps) {missing+=m.ground;m.ground=0;}
        if (missing>1./1024) {++unlit;return original;}
        if (missing>1e-9) ++absorbed;
        high=std::max(high,missing);
        return m;
    }
    void print(const char* name) const {
        std::cout<<name<<" invalid="<<invalid<<" unlit="<<unlit<<" absorbed="<<absorbed
                 <<" maxAbsorbed="<<high<<"\n";
    }
};

void pin(const Metrics& m,const Metrics& adjacent,int width) {
    using barlight::check;
    bool small=width==320;
    check(m.n==(small?328:9061) && adjacent.pairs==(small?325:9824),"support changed");
    check(std::abs(m.rms(Lane)-(small?1.841173002:1.36030122))<1e-6,"wrong fixed RGB");
    check(std::abs(m.rms(One)-(small?.1147149246:.6578989545))<1e-6,"wrong one RGB");
    check(std::abs(adjacent.jump(One)-(small?.1436186647:.7214506861))<1e-6,"wrong union");
}
void witness(const Rows& rows,int x,int y) {
    const auto& r=rows.at({x,y});
    barlight::check(r.active,"missing witness");
    std::cout<<"site="<<x<<","<<y<<" goalTop="<<r.goal.top<<" goalFloor="<<r.goal.ground
             <<" goalRGB="<<r.truth.x<<","<<r.truth.y<<","<<r.truth.z<<"\n";
    for(int i=0;i<Count;++i) {
        V d=r.rgb[i]-r.truth;
        std::cout<<names[i]<<" top="<<r.mass[i].top<<" floor="<<r.mass[i].ground
                 <<" signed="<<d.x<<","<<d.y<<","<<d.z<<" peak="<<peak(d)<<"\n";
    }
    if (x==694) {
        barlight::check(std::abs(r.mass[One].top-.04657219019)<1e-7 &&
                        std::abs(r.mass[Lane].top-1./30)<1e-8,"lost cancellation geometry");
        barlight::check(std::abs(peak(r.rgb[One]-r.truth)-peak(r.rgb[Lane]-r.truth)-4.089009489)<1e-5,
                        "lost cancellation RGB");
    }
    if (x==652)
        barlight::check(std::abs(r.mass[One].top-.07748787)<1e-7 && r.mass[Lane].top==0,
                        "lost hidden top");
}
} // namespace tempo
