#pragma once
#include "world.h"
constexpr double dx[]={.375,.875,.125,.625},dy[]={.125,.375,.625,.875};
enum Arm{ Center, SpecOnly, First, Mean, Weighted, Selective, MaskNdf, Ndf, Sample, Arms };
const char* label[]={"center","spec-only","first","covered","weighted","select","mask-ndf","ndf","sample"};
struct Group {
    int face;
    array<V,4> n{};
    array<double,4> weight{};
};
struct Counts {
    int groups=0,hits=0,partial=0,split=0,select=0,invalid=0;
};
struct Pixel {
    Film f[Arms];
    Counts count;
    int cause=0;
    double maxLoss=0;
    bool mixed=false;
    void add(const Pixel& p,double k) {
        for(int i=0;i<Arms;i++) f[i].add(p.f[i],k);
        count.groups+=p.count.groups; count.hits+=p.count.hits;
        count.partial+=p.count.partial; count.split+=p.count.split;
        count.select+=p.count.select;count.invalid+=p.count.invalid;
        if(p.maxLoss>maxLoss) {maxLoss=p.maxLoss;cause=p.cause;}
        mixed|=p.mixed;
    }
};
struct Inputs {
    vector<Face> faces;
    vector<Group> groups;
    Stack hits;
    array<V,4> look;
    vector<unsigned> raw;
    bool mixed=false;
    void collect(const Camera& cam,int x,int y) {
        cam.collect(x,y,faces);
        groups.clear();mixed=false;
        raw.assign(faces.size(),0);
        vector<int> previous;
        for(int k=0;k<4;k++) {
            V ray=cam.ray(x+dx[k],y+dy[k]);
            look[k]=normalize(ray)*(-1);
            stackAt(faces,ray,false,hits);
            for(auto h:hits) raw[h.at]|=1u<<k;
            double T=1;
            int depth=0;
            for(auto h:hits){
                if(!k) previous.push_back(h.draw);
                else mixed|=depth>=int(previous.size()) || previous[depth]!=h.draw;
                depth++;
                double alpha=faces[h.at].draw->m.opacity;
                auto it=find_if(groups.begin(),groups.end(),[&](auto& g){return g.face==h.at;});
                if(it==groups.end()){groups.push_back({h.at});it=prev(groups.end());}
                it->weight[k]=T*alpha*.25;
                it->n[k]=h.normal;
                T*=1-alpha;
                if(T==0) break;
            }
            mixed|=int(previous.size())!=depth;
        }
    }
};
Material material(const Face& f,bool stress) {
    auto m=f.draw->m;
    // Clearly separate the all-glossy stress from the source materials.
    if(stress) m.rough=.10;
    return m;
}
double denom(Material m,V n,V v){
    V h=normalize(v+sun);
    return 1-(1-sq(max(.002,sq(m.rough))))*sq(clamp(dot(n,h),0.,1.));
}
Pixel estimate(const Inputs& in,const Camera& cam,int x,int y,bool stress) {
    Pixel out;
    out.mixed=in.mixed;
    auto& c=out.count;
    for(auto& g:in.groups){
        c.groups++;
        auto& f=in.faces[g.face];
        auto m=material(f,stress);
        V direct{},diff{},spec{};
        double sx=0,sy=0,wx=0,wy=0,W=0,recip=0,unweighted=0;
        double lo=1,hi=0,minL=1,maxL=-1,minV=1;
        int n=0,first=-1;
        for(int k=0;k<4;k++) if(double w=g.weight[k]){
            if(first<0) first=k;
            W+=w; sx+=dx[k];sy+=dy[k];wx+=w*dx[k];wy+=w*dy[k];
            n++;
            auto normal=g.n[k],view=in.look[k];
            auto light=shade(m,normal,view);
            diff=diff+light.other*w;
            spec=spec+light.spec*w;
            double d=denom(m,normal,view);
            lo=min(lo,d);hi=max(hi,d);
            recip+=w/sq(d); unweighted+=1/sq(d);
            minL=min(minL,dot(normal,sun));maxL=max(maxL,dot(normal,sun));
            minV=min(minV,dot(normal,view));
        }
        c.hits+=n;c.partial+=n<4;
        direct=diff+spec;
        auto at=[&](double a,double b,double* den=nullptr){
            V ray=cam.ray(x+a,y+b),normal;
            if(!f.plane(ray,normal,true)){c.invalid++; normal=g.n[first];}
            V view=normalize(ray)*(-1);
            if(den) *den=denom(m,normal,view);
            return shade(m,normal,view);
        };
        auto center=at(.5,.5);
        double meanD=1;
        auto covered=at(sx/n,sy/n,&meanD);
        double d=1;
        auto weighted=at(wx/W,wy/W,&d);
        bool split=n>1 && maxL>0 &&
            ((hi-lo>.125*lo && lo<.5) || minV<.06 || minL<=0 || maxL-minL>.06);
        c.split+=split; c.select+=split?n:1;
        auto put=[&](Arm a,V signal){out.f[a].add({signal,W},1);};
        put(Center,center.total()*W);
        put(SpecOnly,diff+center.spec*W);
        put(First,shade(m,g.n[first],in.look[first]).total()*W);
        put(Mean,covered.total()*W);
        put(Weighted,weighted.total()*W);
        put(Selective,split?direct:covered.total()*W);
        put(MaskNdf,(covered.other+covered.spec*(sq(meanD)*unweighted/n))*W);
        put(Ndf,weighted.other*W+weighted.spec*(sq(d)*recip));
        put(Sample,direct);
        double loss=peak(center.total()*W-direct);
        if(loss>out.maxLoss){out.maxLoss=loss;out.cause=f.draw->id;}
    }
    return out;
}
struct Errors {
    double sum=0,linear=0,worst=-1;
    int x=-1,y=-1,draw=0,over=0;
    vector<double> values;
    void add(V e,V d,int i=0,int j=0,int cause=0){
        double p=peak(e);
        assert(isfinite(dot2(e)) && isfinite(dot2(d)));
        sum+=dot2(e)/3;linear+=dot2(d)/3;
        over+=p>1; values.push_back(p);
        if(p>worst){worst=p;x=i;y=j;draw=cause;}
    }
    void report(string name) {
        if(values.empty()) return;
        sort(values.begin(),values.end());
        auto n=values.size();
        cout<<name<<" n="<<n<<" linRms="<<sqrt(linear/n)<<" rms="<<sqrt(sum/n)
            <<" p99="<<values[(n-1)*99/100]<<" p999="<<values[(n-1)*999/1000]
            <<" over1="<<over<<" peak="<<worst;
        if(draw) cout<<" xyd="<<x<<","<<y<<","<<draw;
        cout<<"\n";
    }
};
struct Stats {
    Errors all[Sample],stable,edge;
    long long groups=0,hits=0,partial=0,split=0,calls=0,invalid=0;
    void add(const Pixel& p,int x,int y) {
        auto c=p.count;
        groups+=c.groups;hits+=c.hits;partial+=c.partial;
        split+=c.split;calls+=c.select;invalid+=c.invalid;
        auto ref=p.f[Sample];
        for(int i=0;i<Sample;i++){
            V d=p.f[i].L-ref.L,e=p.f[i].code()-ref.code();
            assert(p.f[i].w==ref.w);
            all[i].add(e,d,x,y,p.cause);
            if(i==Center) (p.mixed?edge:stable).add(e,d,x,y,p.cause);
        }
    }
    void report(string name) {
        cout<<name<<" groups="<<groups<<" hits="<<hits<<" partial="<<partial
            <<" split="<<split<<" selectiveCalls="<<calls<<" fallback="<<invalid<<endl;
        for(int i=0;i<Sample;i++) all[i].report(label[i]);
        stable.report("same-draw-stacks");edge.report("mixed-stacks");
    }
};
void census(const World& world,int w,int frame,int stride=1) {
    vector<Camera> cameras;
    for(int j=0;j<8;j++) cameras.emplace_back(world,w,frame+.5*j/8);
    Inputs in;
    Stats stats[2];
    Errors byDraw[2][14];
    assert(w%stride==0 && cameras[0].height%stride==0);
    for(int v=0;v<cameras[0].height;v+=stride) for(int u=0;u<w;u+=stride){
        uint32_t r=(v*w+u+19u)*0x9e3779b1u;
        r^=r>>16; r*=0x85ebca6bu; r^=r>>13;
        int x=u+int(r%stride),y=v+int(r/stride%stride);
        Pixel p[2];
        for(auto& cam:cameras){
            in.collect(cam,x,y);
            for(int k=0;k<2;k++) p[k].add(estimate(in,cam,x,y,k),.125);
        }
        for(int k=0;k<2;k++){
            stats[k].add(p[k],x,y);
            if(int id=p[k].cause){
                auto a=p[k].f[Center],b=p[k].f[Sample];
                byDraw[k][id].add(a.code()-b.code(),a.L-b.L,x,y,id);
            }
        }
    }
    for(int k=0;k<2;k++){
        cout<<"frame="<<frame<<" width="<<w<<" stride="<<stride<<" stress="<<k<<" ";
        stats[k].report("U8");
        for(auto& e:byDraw[k]) if(e.worst>.1) e.report("by-cause");
    }
    cout<<flush;
}
