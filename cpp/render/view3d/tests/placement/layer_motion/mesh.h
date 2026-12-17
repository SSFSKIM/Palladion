#pragma once
// Material-point displacements in the neutral geometric model, not
// brightness errors. Exact per-pose ray hits, including transparency.
struct Traffic {
    I rays=0,candidates=0,stack=0,visible=0,opening=0,extra=0,off=0,back=0;
    I multi=0,separate=0,maxHidden=0;
    double sum=0,front=0,best=0,diam=0,missing=0;
    struct Metric {
        double step=0;
        I misses=0;
        array<V,576> exposure{};
        void note(int k,V d) {
            misses+=peak(d)>1e-8;
            step=max(step,peak(d));
            exposure[k]=exposure[k]+d/8;
        }
        void print() const {
            double p=0,sum=0;
            for(auto e:exposure) {p=max(p,peak(e));sum+=dot2(e);}
            cout<<" "<<misses<<","<<step<<","<<p<<","<<sqrt(sum/(576*3));
        }
    };
    Metric single;
    array<Metric,4> layers;
    void evaluate(const Camera& now,const Camera& start,double x,double y,int site) {
        vector<Face> tris,source;
        Stack hits,src;
        now.collect(int(x),int(y),tris);
        V ray=now.ray(x,y);
        stackAt(tris,ray,true,hits);
        ++rays;
        candidates+=tris.size();
        stack+=hits.size();
        vector<pair<V,double>> displacements;
        double trans=1,total=0;
        V mean{},truth{},flat{};
        array<V,4> matched{};
        for(auto& h:hits) {
            const auto& p=now.poses[h.draw-1];
            const auto& q=start.poses[h.draw-1];
            double weight=trans*p.d->m.opacity;
            trans*=1-p.d->m.opacity;
            ++visible;
            truth=truth+p.d->m.base*weight;
            V local=p.rot.inverse(ray*h.z-p.origin);
            V v=q.origin+q.rot.map(local);
            double z=dot(v,start.forward);
            double u=160+start.focal*dot(start.right,v)/z;
            double w=90-start.focal*dot(start.up,v)/z;
            V flow{u-x,w-y,0};
            mean=mean+flow*weight;
            total+=weight;
            displacements.emplace_back(flow,weight);
            if(z<.1 || z>100 || u<0 || u>=320 || w<0 || w>=180) {
                ++off;missing+=weight;
            } else {
                start.collect(int(u),int(w),source);
                opening+=source.size();
                stackAt(source,start.ray(u,w),true,src);
                if(displacements.size()==1) {
                    double b=1;
                    for(auto a:src) {
                        auto m=source[a.at].draw->m;
                        flat=flat+m.base*(b*m.opacity);
                        b*=1-m.opacity;
                        if(!b) break;
                    }
                }
                bool found=false;
                int opaque=-1;
                for(int i=0;i<int(src.size());i++) {
                    auto a=src[i];
                    if(a.draw==h.draw && source[a.at].index==tris[h.at].index) {
                        if(abs(a.z-z)>1e-6) throw runtime_error("wrong material point");
                        found=true;
                        for(int k=0;k<4;k++)
                            if(opaque<0 || i-opaque<=k)
                                matched[k]=matched[k]+source[a.at].draw->m.base*weight;
                        if(opaque>=0) {
                            ++extra;
                            missing+=weight;
                            maxHidden=max(maxHidden,I(i-opaque));
                        }
                        break;
                    }
                    if(opaque<0 && source[a.at].draw->m.opacity==1) opaque=i;
                }
                if(!found) {
                    Face f(q,p.d->faces[tris[h.at].index]);
                    if(f.front || p.d->m.opacity!=1) throw runtime_error("missing projected hit");
                    ++back;missing+=weight;
                }
            }
            if(!trans) break;
        }
        single.note(site,flat-truth);
        for(int k=0;k<4;k++) layers[k].note(site,matched[k]-truth);
        if(!total) return;
        sum+=total;
        mean=mean/total;
        double distance=0;
        for(auto [v,w]:displacements) {
            front+=w*dot2(v-displacements.front().first);
            best+=w*dot2(v-mean);
            for(auto [q,b]:displacements)
                if(w>=.05 && b>=.05) distance=max(distance,length(v-q));
        }
        multi+=displacements.size()>1;
        separate+=distance>1;
        diam=max(diam,distance);
    }
    void print(int f) const {
        cout<<"mesh f="<<f<<" rays="<<rays<<" candidates="<<candidates<<" allHits="<<stack
            <<" visible="<<visible<<" multi="<<multi<<" separated="<<separate<<" diam="<<diam
            <<" frontRMS="<<sqrt(front/sum)<<" bestRMS="<<sqrt(best/sum)
            <<" sourceCandidates="<<opening<<" hidden="<<extra<<" need="<<maxHidden
            <<" off="<<off<<" back="<<back<<" missingWeight="<<missing/sum<<endl;
        cout<<"base f="<<f<<" front";
        single.print();
        cout<<" k0..3";
        for(auto& m:layers) m.print();
        cout<<endl;
        if(layers.back().step>1e-8) throw runtime_error("missing layer");
    }
};
void mesh() {
    World world;
    I nontrivial=0;
    for(int f:{17,51,31,83}) {
        Traffic cost;
        Camera start(world,320,f);
        for(int j=1;j<8;j++) {
            Camera now(world,320,f+j/16.);
            for(int y=5;y<180;y+=10) for(int x=5;x<320;x+=10)
                cost.evaluate(now,start,x+.375,y+.125,(y/10)*32+x/10);
        }
        cost.print(f);
        nontrivial+=cost.separate;
    }
    if(!nontrivial) throw runtime_error("no velocity disagreement");
}
