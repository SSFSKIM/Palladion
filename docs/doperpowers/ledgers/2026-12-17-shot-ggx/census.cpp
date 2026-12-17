// Authored W3d materials, pixel-centre model vs four point lanes.
// Track broad GGX errors only, with actual roughness and a separate lamp edit.
// This is not a driver rasterizer or a production exactness comparison.
#include "world.h"

namespace broad {
constexpr int W=320,H=180,T=8;
const V lamps[2]={sun,normalize({-.55,.26,.78})};
constexpr double sx[]={.375,.875,.125,.625},sy[]={.125,.375,.625,.875};
struct ID {
    int draw,triangle;
    bool front;
    V normal;
};
struct Signature {
    vector<ID> ids;
    bool initialized=false,continuous=true,single=true;
    double spread=0;
    bool same(const Signature& other)const {
        if(!continuous||!other.continuous||ids.size()!=other.ids.size())return false;
        for(size_t k=0;k<ids.size();k++)
            if(ids[k].draw!=other.ids[k].draw||ids[k].front!=other.ids[k].front)return false;
        return true;
    }
    void visit(const Stack& hits,const vector<Face>& faces) {
        if(!continuous)return;
        size_t k=0;
        for(auto& h:hits){
            auto& f=faces[h.at];
            if(!initialized)ids.push_back({h.draw,f.index,f.front,h.normal});
            else {
                if(k>=ids.size()||ids[k].draw!=h.draw||ids[k].front!=f.front){
                    continuous=false;return;
                }
                single&=ids[k].triangle==f.index;
                spread=max(spread,dot2(ids[k].normal-h.normal));
            }
            ++k;
            if(f.draw->m.opacity==1)break;
        }
        continuous&=k==ids.size();
        initialized=true;
    }
    unsigned mask()const {
        unsigned b=0;
        for(auto x:ids)b|=1u<<x.draw;
        return b;
    }
};
struct Parts {
    Film total;
    V spec{};
    void add(Light l,double weight){
        total.add({l.total(),1},weight);
        spec=spec+l.spec*weight;
    }
    void add(const Parts& p,double weight){
        total.add(p.total,weight);
        spec=spec+p.spec*weight;
    }
};
struct Dose {
    Parts center,lanes,centroid,begin,end;
    Film initial,finalPose;
    bool constantOpacity=true;
    V first{},last{},laneFirst{},laneLast{};
    void pose(const Parts& c,const Parts& p,const Parts& b,int j) {
        center.add(c,1./T);
        lanes.add(p,1./T);
        centroid.add(b,1./T);
        if(!j){first=c.spec;begin=b;laneFirst=p.spec;}
        if(j==T-1){last=c.spec;end=b;laneLast=p.spec;}
        if(!j)initial=c.total;
        finalPose=c.total;
        constantOpacity&=abs(initial.w-c.total.w)<1e-9;
    }
};
struct Meter {
    long bins=0,faceVisits=0,tests=0,hits=0,centers=0,extra=0,planar=0;
    void print()const{
        cout<<" collect "<<bins<<" faces "<<faceVisits<<" tests "<<tests<<" hits "<<hits
            <<" uniqueCenters "<<centers<<" perLane "<<extra<<" backProjected "<<planar<<"\n";
    }
};
struct Sample {
    Signature signature;
    Dose d[2];
    int x,y,f;
    double gradient=0;
    bool extrapolated=false;
    int moved=0,visible=0,lanes=0;
};
struct Query {
    vector<Face> faces;
    Stack hits;
    struct Fragment {
        int id;
        array<Light,2> lighting;
        int count=0;
        double weight=0,x=0,y=0;
    };
    vector<Fragment> unique;
    Meter w;
    void pose(const Camera& cam,Sample& a,int j) {
        cam.collect(a.x,a.y,faces);w.faceVisits+=faces.size();++w.bins;
        unique.clear();
        Parts center[2],point[2],centroid[2];
        V origin=cam.ray(a.x+.5,a.y+.5);
        for(int k=0;k<4;k++){
            V ray=cam.ray(a.x+sx[k],a.y+sy[k]);
            stackAt(faces,ray,false,hits);
            w.tests+=faces.size();w.hits+=hits.size();
            a.signature.visit(hits,faces);
            double alpha=1;
            for(auto& h:hits) {
                auto& face=faces[h.at];auto m=face.draw->m;
                auto it=find_if(unique.begin(),unique.end(),[&](auto& e){return e.id==h.at;});
                if(it==unique.end()) {
                    V n{};
                    double z=face.plane(origin,n,true);
                    if(z<=0){a.extrapolated=true;++w.planar;}
                    V eye=normalize(origin)*(z>=0?-1.:1.);
                    Fragment item;item.id=h.at;
                    for(int i:{0,1})item.lighting[i]=shade(m,n,eye,lamps[i]);
                    unique.push_back(item);it=unique.end()-1;++w.centers;
                    // Screen-space normal slope estimate from the interpolation
                    // plane. No point shading is used in this risk indicator.
                    double r=0;
                    for(auto v:{cam.ray(a.x+1.,a.y+.5),cam.ray(a.x+.5,a.y+1.)}){
                        V q{};
                        face.plane(v,q,true);
                        r+=dot2(n-q);
                    }
                    a.gradient=max(a.gradient,alpha*m.opacity*r/sq(sq(m.rough)));
                }
                for(int i:{0,1}){
                    center[i].add(it->lighting[i],alpha*m.opacity*.25);
                    point[i].add(shade(m,h.normal,normalize(ray)*(-1),lamps[i]),alpha*m.opacity*.25);
                }
                it->weight+=alpha*m.opacity*.25;
                ++it->count;it->x+=sx[k];it->y+=sy[k];
                ++w.extra;++a.lanes;
                alpha*=1-m.opacity;
                if(!alpha)break;
            }
        }
        for(auto& item:unique){
            ++a.visible;
            if(item.count==4){
                for(int i:{0,1})centroid[i].add(item.lighting[i],item.weight);
                continue;
            }
            ++a.moved;
            auto& face=faces[item.id];
            V r=cam.ray(a.x+item.x/item.count,a.y+item.y/item.count),n{};
            double z=face.plane(r,n,true);
            assert(z>0);
            for(int i:{0,1})centroid[i].add(shade(face.draw->m,n,normalize(r)*(-1),lamps[i]),item.weight);
        }
        for(int i:{0,1})a.d[i].pose(center[i],point[i],centroid[i],j);
    }
    Sample get(const vector<Camera>& poses,int x,int y,int frame) {
        Sample s{};s.x=x;s.y=y;s.f=frame;
        for(int j=0;j<T;j++)pose(poses[j],s,j);
        return s;
    }
};
vector<Camera> cameras(const World& world,int frame,int w=W,double offset=0){
    vector<Camera> out;
    for(int j=0;j<T;j++)out.emplace_back(world,w,frame+.5*(j+offset)/T);
    return out;
}
V replaceSpec(const Parts& p,V spec){return Film{p.total.L-p.spec+spec,p.total.w}.code();}
double spatial(const Dose& d){
    return peak(replaceSpec(d.center,d.lanes.spec)-d.center.total.code());
}
double temporal(const Dose& d){
    // Half a step of endpoint correction for a linear change over time.
    return peak(replaceSpec(d.center,d.center.spec+(d.last-d.first)/(2*(T-1)))-d.center.total.code());
}
struct HitStat {
    long n=0;
    double top=0;
    long above[3]{};
    void add(double x){++n;top=max(top,x);above[0]+=x>.25;above[1]+=x>1;above[2]+=x>3;}
    void print(string name)const{
        cout<<name<<" "<<n<<" "<<above[0]<<" "<<above[1]<<" "<<above[2]<<" "<<top<<"\n";
    }
};
struct Site {int x,y,frame;};
struct Picks {
    vector<pair<double,Site>> list;
    void add(double score,const Sample& s){
        if(score>0)list.push_back({score,{s.x,s.y,s.f}});
    }
    vector<Site> best(int k) {
        sort(list.begin(),list.end(),[](const auto& a,const auto& b){return a.first>b.first;});
        vector<Site> result;
        for(auto& [score,p]:list) {
            bool near=false;
            for(auto q:result)near|=abs(p.x-q.x)<=2&&abs(p.y-q.y)<=2;
            if(near)continue;
            result.push_back(p);
            if(int(result.size())>=k)break;
        }
        return result;
    }
};
struct Reference {
    Signature sig;
    Parts value[2];
    long tests=0;
    Reference(const World& w,Site p,int samples,int times,int mode=0,int width=W) {
        vector<Face> faces;Stack hits;
        int stride=samples==89?55:samples==233?144:samples==610?377:0;
        assert(stride||samples==4);
        for(int j=0;j<times;j++){
            double t=p.frame+.5*(j+(mode==1?0:.5))/times;
            Camera cam(w,width,t);
            cam.collect(p.x,p.y,faces);
            for(int i=0;i<samples;i++){
                double u=samples==4?sx[i]:(i+fmod(.72+j*.41421356237,1.))/samples;
                double v=samples==4?sy[i]:((i*stride)%samples+fmod(.35+j*.61803398875,1.))/samples;
                V ray=cam.ray(p.x+u,p.y+v);
                stackAt(faces,ray,true,hits);tests+=faces.size();
                sig.visit(hits,faces);
                double trans=1;
                for(auto& h:hits) {
                    auto m=faces[h.at].draw->m;
                    for(int e:{0,1})value[e].add(shade(m,h.normal,normalize(ray)*(-1),lamps[e]),
                                                  trans*m.opacity/(samples*times));
                    trans*=1-m.opacity;
                    if(!trans)break;
                }
            }
        }
    }
};
void inspect(const World& w,Site p,const Sample& s) {
    Reference dense(w,p,233,32),coarse(w,p,89,16),space(w,p,233,8,1),time(w,p,4,32);
    cout<<"p "<<p.frame<<" "<<p.x<<" "<<p.y<<" mask "<<s.signature.mask()
        <<" gradient "<<s.gradient<<" stable "<<(s.signature.same(dense.sig)&&s.signature.same(coarse.sig)
           &&s.signature.same(space.sig)&&s.signature.same(time.sig))<<" oneFace "<<dense.sig.single
        <<" chord "<<sqrt(dense.sig.spread)
        <<" projectedBack "<<s.extrapolated<<" directTests "<<dense.tests<<"\n";
    for(int e:{0,1}) {
        auto& d=s.d[e];auto& ref=dense.value[e];
        auto base=d.center.total.code(),goal=ref.total.code();
        auto test=[&](V spec){return peak(replaceSpec(d.center,spec)-goal);};
        V extrap=d.lanes.spec+(d.last-d.first)/(2*(T-1));
        cout<<"lamp "<<e<<" refDelta "<<peak(goal-coarse.value[e].total.code())
            <<" beauty "<<peak(base-goal)<<" specOnly "<<peak(base-replaceSpec(d.center,ref.spec))
            <<" space "<<peak(base-replaceSpec(d.center,space.value[e].spec))
            <<" time "<<peak(replaceSpec(d.center,d.lanes.spec)-replaceSpec(d.center,time.value[e].spec))
            <<" laneErr "<<test(d.lanes.spec)<<" endErr "<<test(extrap)<<" exactSpecErr "<<test(ref.spec)
            <<" allLaneErr "<<peak(d.lanes.total.code()-goal)<<"\n";
    }
}
void survey(const World& world,int frame) {
    auto poses=cameras(world,frame);
    Query q;
    array<array<HitStat,6>,2> stats{};
    array<Picks,5> picks;
    long stable=0,one=0,empty=0,back=0;
    for(int y=0;y<H;y++)for(int x=0;x<W;x++){
        auto s=q.get(poses,x,y,frame);
        if(s.signature.ids.empty()&&s.signature.continuous){++empty;continue;}
        int group=s.signature.continuous?(s.signature.single?0:1):2;
        stable+=group!=2;one+=group==0;back+=s.extrapolated;
        for(int e:{0,1}){
            auto& d=s.d[e];
            double a=spatial(d),b=temporal(d);
            stats[e][2*group].add(a);stats[e][2*group+1].add(b);
            if(group==1&&!s.extrapolated){picks[2*e].add(a,s);picks[2*e+1].add(b,s);}
            if(!group&&!s.extrapolated)picks[4].add(max(a,b),s);
        }
    }
    cout<<"frame "<<frame<<" stable "<<stable<<" single "<<one<<" empty "<<empty<<" back "<<back;
    q.w.print();
    cout<<"label n above.25 above1 above3 max\n";
    for(int e:{0,1})for(int j=0;j<6;j++)
        stats[e][j].print(to_string(e)+":"+array<string,6>{"oneLane","oneTime","sheetLane","sheetTime","changeLane","changeTime"}[j]);
    vector<int> seen;
    for(int k=0;k<5;k++)for(auto p:picks[k].best(3)){
        int id=p.x+p.y*W;
        if(find(seen.begin(),seen.end(),id)!=seen.end())continue;
        seen.push_back(id);cout<<"pick "<<k<<" ";
        inspect(world,p,q.get(poses,p.x,p.y,frame));
    }
    cout<<flush;
}
} // namespace broad
#include "check.h"
#include "track.h"
int main(int argc,char**argv){
    if(argc!=2)return 2;
    cout<<fixed<<setprecision(6);
    World w;
    if(string(argv[1])=="survey")for(int frame:{17,51})broad::survey(w,frame);
    else if(string(argv[1])=="check")broad::check(w);
    else if(string(argv[1])=="track")broad::track(w);
    else return 2;
}
