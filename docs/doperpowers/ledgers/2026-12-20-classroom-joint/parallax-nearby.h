#pragma once
// Fixed 24mid. Only the authored lift coefficient changes. Observe the
// actual pictures before intervening on the Screen and light inputs.
namespace room::refine::nearby {
constexpr int steps=24;
using Lights=array<Light,steps>;
struct Sample {
    Reader48 src;
    array<Image,2> images;
    array<vector<Lights>,2> light;
    Sample(const World& w,const vector<Pixel>& sites,const string& path):src(path.c_str()){
        for(int f=0;f<2;++f){
            light[f].resize(sites.size());
            images[f]=fresh(w,src,sites,f,steps,"nearby",
                [&](int j,int i,const Light& x){light[f][i][j]=x;});
        }
    }
};

struct Test {
    ink::TimeRuns runs{steps};
    ink::TimeBill grouped,single;
    sweep::Singletons separate;
    void add(const ink::State& s,const Light& x){
        runs.add(s,x,grouped);
        separate.add(s,x,single);
    }
    V finish(){return runs.finish(grouped).base;}
};

inline void compare(const Sample& a,const Sample& b,int f,int i,const string& lift){
    const auto [x,y]=pixel(i);
    Test aa,ab,ba,bb;
    int masks=0,changes=0,first=-1;
    double area=0,paint=0,taps=0,light=0;
    bool sameExposure=true;
    for(int j=0;j<steps;++j){
        const int k=2*j+1;
        check(a.src.tick(f,k)==b.src.tick(f,k),"neighbour shutter drift");
        const auto s=sweep::read(a.src.at(i,f,k)).screen;
        const auto t=sweep::read(b.src.at(i,f,k)).screen;
        const auto& u=a.light[f][i][j];
        const auto& v=b.light[f][i][j];
        sameExposure&=(s.a==1)==(t.a==1);
        aa.add(s,u);ab.add(s,v);ba.add(t,u);bb.add(t,v);
        area=max(area,abs(s.a-t.a));paint=max(paint,peak(s.o-t.o));
        light=max(light,peak(u.base-v.base));
        for(int l=0;l<4;++l)taps=max(taps,abs(s.b[l]-t.b[l]));
        if(!(s==t))++changes;
        if(j){
            const bool cutA=!(s==sweep::read(a.src.at(i,f,k-2)).screen);
            const bool cutB=!(t==sweep::read(b.src.at(i,f,k-2)).screen);
            if(cutA!=cutB){
                if(first<0)first=j;
                ++masks;
            }
        }
    }
    const V old=aa.finish(),now=bb.finish();
    check(illumination_detail::same(old,a.images[f].signal(i).rgb)&&
          illumination_detail::same(now,b.images[f].signal(i).rgb),"unexpected replay");
    const auto u=aa.separate.output(steps),v=bb.separate.output(steps);
    cout<<"nearbySite lift="<<lift<<" frame="<<200+f<<" x="<<x<<" y="<<y
        <<" changed="<<changes<<" cuts="<<masks<<" firstCut="<<first
        <<" maxAlpha="<<area<<" maxPaint="<<paint<<" maxTap="<<taps<<" maxLight="<<light
        <<" oldR="<<old.x<<" newR="<<now.x<<" deltaR="<<now.x-old.x
        <<" singletonDeltaR="<<v.rgb.x-u.rgb.x<<" comparable="<<sameExposure;
    // Diagnostic only. Never quote a crossover with an absent sample.
    if(sameExposure)cout<<" oldStateNewLightR="<<ab.finish().x<<" newStateOldLightR="<<ba.finish().x;
    cout<<'\n';
    if(i==witness::focus&&f&&first>=0){
        for(int j=max(first-1,0);j<=min(first+1,steps-1);++j){
            const int k=2*j+1;
            const auto s=sweep::read(a.src.at(i,f,k)).screen;
            const auto t=sweep::read(b.src.at(i,f,k)).screen;
            cout<<"nearbyStep lift="<<lift<<" j="<<j<<" tick="<<b.src.tick(f,k)
                <<" alpha="<<s.a<<","<<t.a<<" paintR="<<s.o.x<<","<<t.o.x
                <<" lightR="<<a.light[f][i][j].base.x<<","<<b.light[f][i][j].base.x<<'\n';
        }
    }
}

inline void inspect(const World& w,const filesystem::path& dir){
    vector<Pixel> sites;
    for(int i=0;i<sweep::count;++i)sites.push_back(pixel(i));
    Sample c(w,sites,(dir/"70").string());
    check(c.images[1].signal(witness::focus).bytes.x==214,"wrong C glint");
    for(string lift:{"69.9","69.975","70.025","70.1"}){
        Sample edited(w,sites,(dir/lift).string());
        quality::Score jump;
        vector<quality::Signal> prior;
        for(int f=0;f<2;++f){
            quality::Score score;
            int worst=0;
            double largest=-1;
            for(int i=0;i<sweep::count;++i){
                const auto delta=edited.images[f].signal(i)-c.images[f].signal(i);
                score.add(sites[i],delta);
                if(f)jump.add(sites[i],delta-prior[i]);
                else prior.push_back(delta);
                if(peak(delta.rgb)>largest){largest=peak(delta.rgb);worst=i;}
            }
            score.print("nearby "+lift+" "+to_string(200+f));
            compare(c,edited,f,worst,lift);
            if(f&&worst!=witness::focus)compare(c,edited,f,witness::focus,lift);
        }
        jump.print("nearby "+lift+" jump");
    }
}
} // namespace room::refine::nearby
