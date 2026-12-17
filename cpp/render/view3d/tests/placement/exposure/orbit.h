#pragma once
#include "../screen/mesh.h"
// A fixed four-point overlay. Reuse the exact same scene hits on
// both sides of the one-ULP edit. No new quadrature or jitter.
using Track=array<Film,8>;
V partition(const Track& poses,int cut,bool hold=false) {
    auto scene=[&](int i,int j) {
        Film b;
        for(;i<j;++i) b.add(poses[i],1.);
        // Each call's denominator comes from its interval.
        return b;
    };
    auto interval=[&](int i,int j,double pm) {
        if(i==j) return V{};
        int l=hold?0:i,r=hold?8:j;
        Film m;
        m.add(scene(l,r),1./(r-l));
        return each(m.code(),[&](double c){return dec(pm+.5*c/255);})*((j-i)/8.);
    };
    V a=interval(0,cut,.25)+interval(cut,8,.25+1./4096);
    return each(a,[](double x){return 255*enc(x);});
}
struct Sensitivity {
    I n=0,over1=0,over4=0,over8=0,darker=0,byte4=0;
    double peakCode=0,sqsum=0;
    array<int,4> where{};
    void add(V a,V b,int x,int y,int f,int j) {
        V e=b-a;
        double p=peak(e);
        if(p>peakCode){peakCode=p;where={x,y,f,j};}
        ++n;over1+=p>1;over4+=p>4;over8+=p>8;
        darker+=min({e.x,e.y,e.z})< -1;
        auto quant=[](double x){return floor(x+.5);};
        byte4+=peak(each(a,quant)-each(b,quant))>=4;
        sqsum+=dot2(e)/3;
    }
    void log(const char* label) const {
        cout<<label<<" n="<<n<<" rms="<<sqrt(sqsum/n)<<" peak="<<peakCode
            <<" over1="<<over1<<" over4="<<over4<<" over8="<<over8<<" darker1="<<darker
            <<" byte4="<<byte4<<" xyfj="<<where[0]<<","<<where[1]<<","<<where[2]<<","<<where[3]<<endl;
    }
};
struct Effects {
    Sensitivity all,maximum,hold,mid,previous;
    void test(const Track& poses,int x,int y,int f) {
        V baseline=partition(poses,8),worst=baseline;
        int cut=1;
        for(int j=1;j<8;j++) {
            V v=partition(poses,j);
            all.add(baseline,v,x,y,f,j);
            if(j==4) mid.add(baseline,v,x,y,f,j);
            if(peak(v-baseline)>peak(worst-baseline)) {cut=j;worst=v;}
        }
        maximum.add(baseline,worst,x,y,f,cut);
        hold.add(baseline,partition(poses,cut,true),x,y,f,cut);
        // A constant PM edit has no class transition at all.
        previous.add(baseline,partition(poses,0),x,y,f,0);
    }
    void log()const {
        all.log("all cuts");mid.log("middle");maximum.log("worst cut");hold.log("hold at worst");
        previous.log("constant change");
        if(previous.peakCode>.06226 || hold.peakCode>.06226) throw runtime_error("wrong constant edit");
    }
};
void survey(const World& world,const Layout& mask,const vector<pair<int,int>>& sites) {
    StackProbe probe;
    Effects results[2];
    for(auto [x,y]:sites) for(int f=0;f<96;++f) {
        auto p=probe.capture(world,x,y,f,mask);
        for(int k=0;k<2;k++) {
            Track t{};
            for(int j=0;j<8;++j) {
                // Uniform half-transparent veil, or an opaque vertical
                // half-pixel stroke covering lanes 0 and 2.
                if(k==0) for(auto ray:p[3].pose[j]) t[j].add(ray,.25);
                else for(int i:{1,3}) t[j].add(p[3].pose[j][i],.5);
            }
            results[k].test(t,x,y,f);
        }
    }
    for(int k=0;k<2;k++) {
        cout<<"sites="<<sites.size()<<" stroke="<<k<<endl;
        results[k].log();
    }
}
void orbitStudy() {
    World w;
    Layout natural(original,false);
    mt19937 rng(4807);
    vector<pair<int,int>> sites;
    for(int y=0;y<9;++y) for(int x=0;x<16;++x) {
        int i=int(rng()%20),j=int(rng()%20);
        sites.emplace_back(x*20+i,y*20+j);
    }
    survey(w,natural,sites);
    survey(w,natural,{{159,77},{160,75},{188,121},{241,140},{217,61},{254,89},{110,99},{189,66}});
}

struct PeakSite {int x,y,frame,cut;bool stroke;};
void denseOrbit() {
    World w;
    Layout nominal(original,false);
    StackProbe direct;
    for(auto site:{PeakSite{166,129,21,6,true},PeakSite{194,132,39,1,false},
                   PeakSite{135,124,20,4,true},PeakSite{135,124,20,4,false},
                   PeakSite{254,89,71,5,true},PeakSite{254,89,71,3,false}}) {
        auto [x,y,f,cut,stroke]=site;
        auto delta=[&](const Track& t){return partition(t,cut)-partition(t,8);};
        auto dense=[&](int n,int times) {
            int stride=n==610?377:987;
            Track data{};
            for(int j=0;j<8;++j) for(int k=0;k<times;k++) {
                double dt=times==1?0.:(k+.5)/times;
                Camera cam(w,320,f+(j+dt)/16.);
                cam.collect(x,y,direct.faces);
                int index=2*(j*times+k)+1;
                double dx=fmod(.19+index*.6180339887498949,1.);
                double dy=fmod(.73+index*.414213562373095,1.);
                for(int i=0,l=0;i<n;i++,l=(l+stride)%n) {
                    double u=(i+dx)/n;
                    if(stroke) u=.5+.5*u;
                    auto ray=cam.ray(x+u,y+(l+dy)/n);
                    data[j].add(direct.sample(ray,true),1./(times*n));
                }
            }
            return delta(data);
        };
        auto coarse=direct.capture(w,x,y,f,nominal);
        Track t{};
        for(int j=0;j<8;++j) for(int i=0;i<4;++i)
            if(!stroke || i%2) t[j].add(coarse[3].pose[j][i],stroke?.5:.25);
        auto left=dense(1597,1),ref=dense(1597,12);
        auto spatial=dense(610,12),temporal=dense(1597,6);
        cout<<"xy="<<x<<","<<y<<" f="<<f<<" cut="<<cut<<" stroke="<<stroke
            <<" stock="<<peak(delta(t))<<" denseLeft="<<peak(left)<<" dense="<<peak(ref)
            <<" signed="<<ref.x<<","<<ref.y<<","<<ref.z
            <<" space="<<peak(spatial-ref)<<" time="<<peak(temporal-ref)<<endl;
    }
}
