#pragma once
#include "path.h"
#include <set>

constexpr Pattern joint{{3,-7,7,1,5,-1,-3,-5},{-5,-3,-1,7,3,-7,5,1},150};
using Picture=array<V,width*height>;
using Sequence=vector<Picture>;
Picture take(const Plate& scene,const Exposure& path,int frame,Mode mode) {
    auto batches=plan(mode,path,frame);
    Picture pixels{};
    for(int i=0;i<width*height;++i) {
        int x=i%width,y=i/width;
        V value{};
        for(auto& b:batches) for(int j=0;j<b.count;++j) for(int l=0;l<4;++l) {
            auto p=(b.shifted?joint:original).at(j,l);
            auto light=mode==Dwell?scene.dwell(x+p.x,y+p.y,path):scene.hit(x+p.x,y+p.y,b.x[j]);
            value=value+light*(b.weight/(4*b.count));
        }
        pixels[i]=value;
    }
    return pixels;
}
Picture truth(const Plate& scene,const Exposure& path) {
    Picture p;
    for(int i=0;i<int(p.size());++i) p[i]=scene.integrated(i%width,i/width,path);
    return p;
}
double difference(const Picture& a,const Picture& b) {
    double m=0;
    for(size_t i=0;i<a.size();i++) m=max(m,peak(a[i]-b[i]));
    return m;
}
struct Score {
    I n=0,pairs=0,bad=0,ghost=0;
    double mse=0,delta=0,hi=0,jump=0,ghostHi=0;
    void add(V e,V de,bool linked,bool outside) {
        ++n;mse+=dot2(e)/3;
        hi=max(hi,peak(e));
        bad+=peak(e)>4;
        if(linked) {++pairs;delta+=dot2(de)/3;jump=max(jump,peak(de));}
        if(outside && peak(e)>1) {++ghost;ghostHi=max(ghostHi,peak(e));}
    }
    void log()const {
        cout<<" rms="<<sqrt(mse/n)<<" peak="<<hi<<" adj="<<sqrt(delta/max<I>(pairs,1))
            <<" jump="<<jump<<" over4="<<bad<<" ghost="<<ghost<<" ghostPeak="<<ghostHi;
    }
};
struct PoseWork {
    I poses=0,rasters=0,warm=0,peakPoses=0,peakRasters=0;
    using Key=tuple<double,int,int,int>;
    set<Key> prior;
    int add(const PoseSchedule& p) {
        set<double> places;
        set<Key> keys;
        for(auto& b:p) for(int j=0;j<b.count;j++) {
            auto& s=b.shifted?joint:original;
            places.insert(b.x[j]);
            keys.emplace(b.x[j],s.u[j],s.v[j],(s.mirror>>j)&1);
        }
        poses+=places.size();rasters+=keys.size();
        for(auto k:keys) warm+=!prior.contains(k);
        peakPoses=max(peakPoses,I(places.size()));peakRasters=max(peakRasters,I(keys.size()));
        prior=std::move(keys);
        return places.size();
    }
    void log()const {
        cout<<" poses="<<poses<<" cold4x="<<rasters<<" warm4x="<<warm
            <<" maxPose="<<peakPoses<<" max4x="<<peakRasters;
    }
};
void report(const Plate& scene,const Path& track,const Sequence& exact,const Sequence& same,Mode m) {
    Sequence data;
    PoseWork work;
    array<int,frames> poses{};
    for(int f=0;f<frames;f++) {
        auto p=track.shutter(f);
        auto image=take(scene,p,f,m);
        if(m==History && f) for(size_t i=0;i<image.size();++i)
            image[i]=image[i]*.75+data.back()[i]*.25;
        data.push_back(image);
        poses[f]=work.add(plan(m,p,f));
    }
    double seek=0;
    // Permutation of all frames, each rendered with no earlier pixels.
    for(int j=0;j<frames;j++) {
        int f=(j*37+19)%frames;
        auto cold=take(scene,track.shutter(f),f,m);
        for(size_t i=0;i<cold.size();++i) seek=max(seek,peak(display(cold[i])-display(data[f][i])));
    }
    if(m!=History && seek) throw runtime_error("order-dependent result");
    Score total,temporal,toggle,steady,post,camera;
    Picture prev{},prevT{};
    for(int f=0;f<frames;f++) {
        Score step;
        double signedChange=0,before=0,after=0;
        int at=0,channel=0;
        bool hold=diameter(track.shutter(f))==0;
        bool still=hold && f && difference(exact[f],exact[f-1])==0;
        for(size_t i=0;i<prev.size();i++) {
            V v=display(data[f][i]);
            V e=v-display(exact[f][i]),t=v-display(same[f][i]);
            V d=e-prev[i];
            if(f && peak(d)>abs(signedChange)) {
                at=int(i);
                auto v3=[](V p){return array{p.x,p.y,p.z};};
                auto a=v3(d);
                channel=int(max_element(a.begin(),a.end(),[](double l,double r){return abs(l)<abs(r);})-a.begin());
                signedChange=a[channel];
                before=v3(prev[i])[channel];after=v3(e)[channel];
            }
            bool outside=peak(exact[f][i])<1e-10;
            total.add(e,d,f,outside);
            step.add(e,d,f,outside);
            temporal.add(t,t-prevT[i],f,outside);
            if(f>=43 && f<=57) toggle.add(e,d,true,outside);
            if(still) steady.add(e,d,true,outside);
            if(f==29 || f==37 || f==39 || f==41 || f==58 || f==71 || f==87) post.add(e,d,true,outside);
            if(f>=79 && f<=87) camera.add(e,d,true,outside);
            prev[i]=e;prevT[i]=t;
        }
        bool transition=f && (poses[f]!=poses[f-1] || hold!=(diameter(track.shutter(f-1))==0) ||
                          (f>=43 && f<=57) || f==76 || f==77 || f==30 || f==72 || f==88);
        if(transition) {
            cout<<"change "<<names[m]<<" f="<<f<<" poses="<<poses[f-1]<<"->"<<poses[f];
            step.log();
            cout<<" xyc="<<at%width<<","<<at/width<<","<<channel<<" e="<<before<<","<<after
                <<" signed="<<signedChange<<endl;
        }
    }
    cout<<"all "<<names[m];total.log();cout<<" seek="<<seek;
    if(m!=Dwell) work.log();
    cout<<endl;
    for(auto [label,s]:{pair{"same32",temporal},pair{"chatter",toggle},pair{"still",steady},
                        pair{"stop",post},pair{"camera",camera}}) {
        cout<<label<<" "<<names[m];s.log();cout<<endl;
    }
}
void paired(const Plate& scene,const Path& track,const Sequence& exact,int f) {
    auto p=track.shutter(f),h=track.shutter(37);
    for(double u:{0.,.5,1.}) if(atTime(p,u)!=atTime(h,u)) throw runtime_error("controls disagree");
    double gap=0;int at=-1;
    for(int i=0;i<width*height;i++) {
        double error=peak(display(exact[f][i])-display(exact[37][i]));
        if(error>gap){at=i;gap=error;}
    }
    if(gap<5) throw runtime_error("weak pulse");
    int x=at%width,y=at/width;
    cout<<"paired f="<<f<<" xy="<<x<<","<<y<<" extent="<<diameter(p)<<" trueGap="<<gap
        <<" direct="<<peak(display(scene.direct(x,y,p,512))-display(exact[f][at]))<<endl;
    for(int mode=0;mode<Count;mode++) if(mode!=History) {
        auto a=take(scene,h,37,Mode(mode)),b=take(scene,p,f,Mode(mode));
        if((mode==Gate4 || mode==Gate32 || (mode==Always && f==38)) && difference(a,b)!=0)
            throw runtime_error("non-identical sampling for paired controls");
        V u=display(a[at]),v=display(b[at]),s=display(exact[f][at]),r=display(exact[37][at]);
        cout<<names[mode]<<" observed="<<peak(u-v)<<" abs="<<peak(v-s)<<" delta="<<peak((v-s)-(u-r))<<endl;
    }
}
// Same distribution of positions and same distribution of light powers;
// different pairing. Factorization is valid inside each constant-light
// interval, not across the exchange.
void exchange(const Plate& scene) {
    Picture ref[2],pooled[2],split[2];
    constexpr double dim=.015625;
    for(int k=0;k<2;++k) {
        double a=k?37.9:23.1,b=k?23.1:37.9,mid=(a+b)*.5;
        Exposure all={{a,b,1}},first={{a,mid,1}},last={{mid,b,1}};
        auto light=truth(scene,first),dark=truth(scene,last);
        auto p=take(scene,all,0,Factor),m=take(scene,first,0,Factor),n=take(scene,last,0,Factor);
        for(int i=0;i<width*height;++i) {
            ref[k][i]=display((light[i]+dark[i]*dim)*.5);
            pooled[k][i]=display(p[i]*(.5*(1+dim)));
            split[k][i]=display((m[i]+n[i]*dim)*.5);
        }
        cout<<"exchange="<<k<<" lost="<<difference(pooled[k],ref[k])
            <<" kept="<<difference(split[k],ref[k])<<endl;
    }
    double gap=difference(ref[0],ref[1]);
    cout<<"reversal true="<<gap<<" pooled="<<difference(pooled[0],pooled[1])
        <<" split="<<difference(split[0],split[1])<<" lowerBound="<<gap/2<<endl;
    if(gap<20 || difference(pooled[0],pooled[1])>1e-9) throw runtime_error("exchange not isolated");
}
void validate(const Plate& scene,const Path& track,const Sequence& exact) {
    double delta=0,refine=0;
    for(int f:{7,16,28,36,38,40,43,57,62,70,76,79,86}) {
        auto p=track.shutter(f);
        auto trial=take(scene,p,f,Factor);
        int at=0;
        double worst=-1;
        for(int i=0;i<width*height;++i) {
            double e=peak(display(exact[f][i])-display(trial[i]));
            if(e>worst) {at=i;worst=e;}
        }
        auto dense=[&](int n){return display(scene.direct(at%width,at/width,p,n));};
        auto q=dense(512);
        delta=max(delta,peak(q-display(exact[f][at])));
        refine=max(refine,peak(q-dense(256)));
    }
    cout<<"13 peak controls direct="<<delta<<" refinement="<<refine<<endl;
}
void study(bool held) {
    Path track(held);
    auto scene=graphic(held);
    Sequence exact,same;
    cout<<"held="<<held<<endl;
    for(int f=0;f<frames;++f) {
        auto p=track.shutter(f);
        exact.push_back(truth(scene,p));
        same.push_back(take(scene,p,f,Dwell));
    }
    paired(scene,track,exact,38);paired(scene,track,exact,40);
    exchange(scene);
    validate(scene,track,exact);
    for(int i=0;i<Count;++i) report(scene,track,exact,same,Mode(i));
}