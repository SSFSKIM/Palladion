#pragma once
#include "classes.h"
#include "../cones/confirm.h"
#include "../cones/confirm.h"

// Three static placements on the H stems and one uncovered control.
// All sample points in this pixel have the same plate background.
struct Stem {
    double cut;
    bool left;  // exposed on the left
    double alpha() const {return left?1-cut:cut;}
    bool visible(double x) const {return left?x<cut:x>=cut;}
};
constexpr array<Stem,4> stems={{{.245,true},{.305,true},{.105,false},{1,true}}};
using Four=array<Film,4>;

struct Plate {
    array<Four,8> pose{};
    array<unsigned,8> key{},ordered{};
    double alpha=0;
    V code(int mode,I& calls) const {
        // 0 active, 1 field, 2 x rank. All three keep the original
        // normalized conditional weights; only run breaks can change.
        auto state=[&](int j){return mode==1?0u:mode==2?ordered[j]:key[j];};
        V light{};
        for(int i=0,end;i<8;i=end) {
            end=i+1;
            while(end<8 && state(end)==state(i)) ++end;
            ++calls;
            Film combined;
            for(int j=i;j<end;++j) {
                unsigned eligible=key[j]?key[j]:15u;
                for(int lane=0;lane<4;lane++) if(eligible&(1u<<lane))
                    combined.add(pose[j][lane],1./((end-i)*popcount(eligible)));
            }
            auto color=each(combined.code(),[&](double c){return dec(alpha+(1-alpha)*c/255);});
            light=light+color*((end-i)/8.);
        }
        return each(light,[](double c){return 255*enc(c);});
    }
};
void permutationCheck() {
    Plate a;
    a.alpha=.5;
    for(int j=0;j<8;j++) {
        for(int i=0;i<4;i++) {
            double z=j<4?.001:16;
            a.pose[j][i]={{z,z,z},1};
        }
        a.key[j]=j%2?3:12;
        a.ordered[j]=3;
    }
    I ar=0,fr=0,xr=0;
    auto active=a.code(0,ar),field=a.code(1,fr),rank=a.code(2,xr);
    cout<<"permuted-only runs="<<ar<<","<<fr<<","<<xr<<" delta="<<peak(field-active)<<endl;
    if(ar!=8 || fr!=1 || xr!=1 || peak(field-rank)>1e-9 || peak(field-active)<5)
        throw runtime_error("run key not controlling exposure");
}

struct StackProbe {
    vector<Face> faces;
    Stack stack;
    Film sample(V ray,bool direct) {
        stackAt(faces,ray,direct,stack);
        auto eye=normalize(ray)*(-1);
        Film p;
        double through=1;
        for(auto& h:stack) {
            auto m=faces[h.at].draw->m;
            p.add({shade(m,h.normal,eye).total(),1},through*m.opacity);
            through*=1-m.opacity;
            if(!through) break;
        }
        return p;
    }
    // Independent direct intersections, exact ink area. Reuse a dense
    // shifted lattice on the full pixel, normalize the visible subset of
    // each stem separately per time to avoid a temporal bias.
    array<V,4> truth(const World& w,int x,int y,int f,int n,int times) {
        int stride=n==233?144:n==610?377:n==1597?987:n==4181?2584:0;
        assert(stride);
        Four result{};
        for(int j=0;j<times;j++) {
            Camera cam(w,320,f+.5*(j+.5)/times);
            cam.collect(x,y,faces);
            double ox=fmod(.23+(2*j+1)*.6180339887498949,1.);
            double oy=fmod(.64+(2*j+1)*.414213562373095,1.);
            Four v{};
            array<int,4> count{};
            for(int i=0,k=0;i<n;i++,k=(k+stride)%n) {
                double u=(i+ox)/n;
                Film p=sample(cam.ray(x+u,y+(k+oy)/n),true);
                for(int h=0;h<4;h++) if(stems[h].visible(u)) {v[h].add(p,1);++count[h];}
            }
            for(int h=0;h<4;h++) result[h].add(v[h],1./(times*count[h]));
        }
        array<V,4> out;
        for(int h=0;h<4;h++) {
            double a=stems[h].alpha();
            out[h]=each(result[h].code(),[&](double c){return a*255+(1-a)*c;});
        }
        return out;
    }
    array<Plate,4> capture(const World& w,int x,int y,int f,const Layout& pattern) {
        array<Plate,4> out;
        for(int j=0;j<8;++j) {
            Camera cam(w,320,f+.5*j/8);
            cam.collect(x,y,faces);
            Four p;
            array<pair<double,int>,4> order{};
            for(int i=0;i<4;i++) {
                auto q=pattern.p.at(j,i);
                p[i]=sample(cam.ray(x+q.x,y+q.y),false);
                order[i]={q.x,i};
            }
            sort(order.begin(),order.end());
            for(int h=0;h<4;h++) {
                auto& r=out[h];
                auto stem=stems[h];
                r.pose[j]=p;
                if(!j) r.alpha=count_if(pattern.samples[0].x.begin(),pattern.samples[0].x.end(),
                    [&](float u){return !stem.visible(u);})/64.;
                for(int i=0;i<4;i++) {
                    auto bit=pattern.bit(j,i);
                    bool exposed=stem.visible(pattern.samples[j].x[bit]);
                    if(exposed) r.key[j]|=1u<<i;
                    if(stem.visible(order[i].first)) r.ordered[j]|=1u<<i;
                }
            }
        }
        return out;
    }
};
void meshTrial() {
    World w;
    Layout stock(original,false),joint(choose(),true);
    StackProbe probe;
    const array<pair<int,int>,8> sites={{{159,77},{160,75},{188,121},{241,140},
                                        {217,61},{254,89},{110,99},{189,66}}};
    constexpr int modes=7;
    array<array<Error,modes>,4> errors{};
    I runs[4][4]={};
    for(auto [x,y]:sites) {
        array<array<Error,modes>,4> local{};
        for(int f=0;f<frames;++f) {
            auto a=probe.capture(w,x,y,f,stock),b=probe.capture(w,x,y,f,joint);
            auto ref=probe.truth(w,x,y,f,610,32);
            auto space=probe.truth(w,x,y,f,233,32);
            auto time=probe.truth(w,x,y,f,610,16);
            if(f==0 && x==159) for(int h=0;h<4;h++) {
                cout<<"stem="<<h<<" alphas="<<stems[h].alpha()<<","<<a[h].alpha<<","<<b[h].alpha<<" exposed";
                for(auto m:b[h].key) cout<<" "<<m;
                cout<<endl;
            }
            for(int h=0;h<4;++h) {
                V candidates[]={a[h].code(0,runs[h][0]),b[h].code(0,runs[h][1]),b[h].code(1,runs[h][2]),
                                b[h].code(2,runs[h][3]),space[h],time[h],{}};
                candidates[6]=candidates[1]-candidates[2]+ref[h];
                for(int k=0;k<modes;k++) {
                    // Error accumulator below accepts display codes directly.
                    V e=candidates[k]-ref[h];
                    auto add=[&](Error& r) {
                        ++r.n;r.sum+=dot2(e)/3;r.worst=max(r.worst,peak(e));
                        if(f) {
                            ++r.pairs;r.adj+=dot2(e-r.previous)/3;
                            r.worstDelta=max(r.worstDelta,peak(e-r.previous));
                        }
                        r.previous=e;
                    };
                    add(errors[h][k]);add(local[h][k]);
                }
            }
        }
        for(int h=0;h<4;h++) {
            cout<<"xy="<<x<<","<<y<<" stem="<<h<<" rms/adj";
            for(auto& e:local[h]) cout<<" "<<sqrt(e.sum/e.n)<<"/"<<sqrt(e.adj/e.pairs);
            cout<<endl;
        }
    }
    const char* labels[]={"stock","active","field","rank","space","time","activeVsField"};
    for(int h=0;h<4;h++) {
        cout<<"stem="<<h<<" runs";for(auto n:runs[h]) cout<<" "<<n;cout<<endl;
        for(int k=0;k<modes;k++) errors[h][k].print(labels[k]);
    }
}
