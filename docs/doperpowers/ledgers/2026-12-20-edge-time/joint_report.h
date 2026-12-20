#pragma once
namespace joint {
using Pixel=axis::Pixel;
using tempo::Mass;
using barlight::check;
constexpr double eps=barlight::eps;
enum Arm { Fixed, One, Budget, Rescue, Lit, Clip8, Anchor192, Count };
constexpr const char* names[]{"fixed","one","budget","rescue","lit","clip8","anchor192"};
struct Entry {
    bool active=false,legacy=false,refused=false,bad=false;
    tempo::Changes refined{},coarse{}; // second member unused by the refined-only call
    Mass base{},raw{},safe{},rescue{},lit{},goal{};
    double missing=0;
    std::array<V,Count> rgb{};
    V truth{};
};
using Rows=std::map<Pixel,Entry>;
struct Witness {
    double value=-1;
    int frame=0;
    Pixel pixel{};
    Entry row{};
    void take(double e,int f,Pixel p,const Entry& r) {
        if (e>value) {value=e;frame=f;pixel=p;row=r;}
    }
    void print(const char* name) const {
        if (value<0) return;
        const auto& r=row;
        std::cout<<name<<" value="<<value<<" frame="<<frame<<" at="<<pixel.first<<","<<pixel.second
                 <<" legacy="<<r.legacy<<" refused="<<r.refused<<" bad="<<r.bad
                 <<" missing="<<r.missing<<" base="<<r.base.top<<","<<r.base.ground
                 <<" raw="<<r.raw.top<<","<<r.raw.ground<<" goal="<<r.goal.top<<","<<r.goal.ground
                 <<" truth="<<r.truth.x<<","<<r.truth.y<<","<<r.truth.z<<"\n";
        for (int i=0;i<Count;++i) {
            V d=r.rgb[i]-r.truth;
            std::cout<<names[i]<<" signed="<<d.x<<","<<d.y<<","<<d.z<<" peak="<<peak(d)<<"\n";
        }
    }
};
struct Summary {
    long n=0;
    struct Score {
        double squared=0,high=0,loss=0,clock=0;
        int bytes=0,better=0,worse=0;
        int f=0;
        Pixel p{};
    };
    std::array<Score,Count> arm{};
    void add(int f,Pixel p,const Entry& r,const Entry* prev=nullptr) {
        ++n;
        auto error=[&](int i) {
            V e=r.rgb[i]-r.truth;
            return prev ? e-(prev->rgb[i]-prev->truth) : e;
        };
        double base=peak(error(One));
        for (int i=0;i<Count;++i) {
            V d=error(i);
            auto& s=arm[i];
            double e=peak(d);
            check(std::isfinite(dot2(d)),"nonfinite residual");
            s.squared+=dot2(d);
            if (!prev) {
                // Compare one to independent spatial quadrature on R15;
                // compare corrected masses to a dense-mass anchor oracle.
                int goal=(i==Fixed || i==One) ? Clip8 : Anchor192;
                s.clock+=dot2(r.rgb[i]-r.rgb[goal]);
            }
            if (e>s.high) {s.high=e;s.p=p;s.f=f;}
            if (!prev) s.bytes+=barlight::bytePeak(r.rgb[i],r.truth)>1;
            s.better+=e+1e-6<base;
            s.worse+=e>base+1e-6;
            s.loss=std::max(s.loss,e-base);
        }
    }
    double rms(int i) const {return std::sqrt(arm[i].squared/(3*n));}
    void print(const char* name,bool jump=false) const {
        std::cout<<name<<" n="<<n<<"\n";
        if (!n) return;
        for (int i=0;i<Count;++i) {
            const auto& s=arm[i];
            std::cout<<names[i]<<" rms="<<rms(i)<<" peak="<<s.high
                     <<"@"<<s.f<<":"<<s.p.first<<","<<s.p.second;
            if (!jump) {
                std::cout<<" byteOver1="<<s.bytes;
                if (i<Clip8) std::cout<<((i==Fixed || i==One) ? " vsClip8=" : " vsAnchor192=")
                                      <<std::sqrt(s.clock/(3*n));
            }
            std::cout<<" better="<<s.better<<" worse="<<s.worse<<" maxLoss="<<s.loss<<"\n";
        }
    }
};
struct Report {
    Summary all,old,extra,unlit,adjacent;
    Witness worstBudget,worstLit,loss,missing,worstNew;
    long candidatePairs=0;
    int fallbacks=0,oldFallbacks=0,missingTop=0,missingFloor=0;
    void add(int f,Pixel p,const Entry& r) {
        all.add(f,p,r);
        (r.legacy?old:extra).add(f,p,r);
        double e=peak(r.rgb[Lit]-r.truth);
        worstLit.take(e,f,p,r);
        if (!r.legacy) worstNew.take(e,f,p,r);
        loss.take(e-peak(r.rgb[One]-r.truth),f,p,r);
        if (r.refused) {
            ++fallbacks;
            oldFallbacks+=r.legacy;
            missingTop+=r.base.top<=eps && r.lit.top>eps;
            missingFloor+=r.base.ground<=eps && r.lit.ground>eps;
            unlit.add(f,p,r);
            worstBudget.take(peak(r.rgb[Budget]-r.truth),f,p,r);
            missing.take(r.missing,f,p,r);
        }
    }
    void finish(int width) const {
        bool small=width==320;
        check(old.n==(small?328:9061) && extra.n==(small?467:10315),"wrong expansion");
        check(std::abs(old.rms(Fixed)-(small?1.841173002:1.36030122))<1e-6,"old fixed mismatch");
        check(std::abs(old.rms(One)-(small?.1147149246:.6578989545))<1e-6,"old one mismatch");
        check(std::abs(old.rms(Budget)-(small?.05956865967:.1718355209))<1e-6,"old budget mismatch");
        check(oldFallbacks==(small?0:76),"lost unlit refusals");
        check(adjacent.n>0 && adjacent.n<=candidatePairs,"bad adjacent support");
        std::cout<<"summary width="<<width<<" fallback="<<fallbacks
                 <<" missingTop="<<missingTop<<" missingFloor="<<missingFloor
                 <<" oldFallback="<<oldFallbacks<<" attemptedPairs="<<candidatePairs
                 <<" uncertifiedPairs="<<candidatePairs-adjacent.n<<"\n";
        all.print("all");
        old.print("legacy");
        extra.print("new");
        unlit.print("fallback");
        adjacent.print("adjacent",true);
        worstBudget.print("worstFallback");
        missing.print("largestUnlit");
        worstLit.print("worstLit");
        worstNew.print("worstNewLit");
        loss.print("worstLossVsOne");
    }
};
} // namespace joint
