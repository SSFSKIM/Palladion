// Nonplanar receivers can lie *inside* or above some of the casting geometry.
// Fold the edge updates immediately into O(samples x sites) scratch, no
// persistent profiles. The reference counts every positive-distance hit.
namespace {
struct Stats3 {
    long anchorB=0,anchorT=0,pointB=0,pointT=0,bundleB=0,bundleT=0,bundleS=0;
    long faces=0,groups=0,kept=0,cells=0,candidates=0,crossings=0,tests=0;
    long below=0,mixed=0,passed=0,behind=0,updates=0,multi=0,queries=0,nonzero=0;
    int peak=0;
    void print(string label) const {
        cout<<label;
        for(long x:{faces,groups,kept,cells,candidates,below,mixed,passed,crossings,tests,updates,
                    long(peak),anchorB,anchorT,pointB,pointT,bundleB,bundleT,bundleS,behind,queries,nonzero,multi})
            cout<<" "<<x;
        cout<<endl;
    }
};
struct Wave {
    array<V,S> sites,normals;
    array<int,S> link;
    static constexpr int B=96;
    array<int,B*B> head;
    double near=1e6,far=0;
    static int idx(double x){return clamp(int(floor((x+1)*B/2)),0,B-1);}
    explicit Wave(const model::Mesh& m) {
        head.fill(-1);
        double zMin=H,zMax=0;
        for(int i=0;i<S;i++){
            size_t j=mix(i+793)%(m.indices.size()/3);
            double r=sqrt(rand01(i+1573)),u=rand01(i+6419);
            array<double,3> w{1-r,r*(1-u),r*u};
            for(int k=0;k<3;k++){
                auto b=m.indices[j*3+k]*3;
                auto at=[&](const vector<double>& a){return V{float(a[b]),float(a[b+1]),float(a[b+2])};};
                sites[i]=sites[i]+at(m.positions)*w[k];
                normals[i]=normals[i]+at(m.normals)*w[k];
            }
            normals[i]=unit(normals[i]);
            auto v=sites[i];
            double z=1/(H-v.z);
            int bin=idx(v.x*z)+B*idx(v.y*z);
            link[i]=head[bin];head[bin]=i;
            near=min(near,z);far=max(far,z);
            zMin=min(zMin,v.z);zMax=max(zMax,v.z);
        }
        cout<<"wave sites "<<S<<" height "<<zMin<<".."<<zMax<<" gridB "<<sizeof(head)+sizeof(link)<<endl;
    }
};
struct Lamp {
    V lo;
    explicit Lamp(int edit):lo(corner+(edit?V{-1.19,.66,0}:V{})){}
    V point(int i,int j)const{return light(i,j,0)+(lo-corner);}
    bool cone(V p,const Node& n)const{
        if(n.hi.z<=p.z)return false;
        double a=max(0.,(n.lo.z-p.z)/(H-p.z)),b=(n.hi.z-p.z)/(H-p.z);
        for(int k:{0,1}){
            double x=axis(p,k),u=axis(lo,k)-x,v=u+2*sizeL;
            if(x+min(a*u,b*u)>axis(n.hi,k)||x+max(a*v,b*v)<axis(n.lo,k))return false;
        }
        return true;
    }
};
// Anchor and independent single-ray control. No assumption that all
// intersections inside a leaf are forward along the ray.
bool hit3(const Tri& t,V p,V d,long& behind){
    auto [a,b,c]=t;
    V e=b-a,f=c-a,g=cross(d,f),q=p-a,h=cross(q,e);
    double det=dot(e,g);
    if(det==0)return false;
    double x=dot(q,g)/det,y=dot(d,h)/det;
    if(x<0||y<0||x+y>1)return false;
    double z=dot(f,h)/det;
    behind+=z<=0;
    return z>0&&z<1;
}
int direct(const Mesh& mesh,V p,V d,long& boxes,long& triangles,long& behind,int idx=0) {
    auto& n=mesh.b[idx];++boxes;
    double l=0,h=1;
    for(int k:{0,1,2}) {
        double x=axis(p,k),u=axis(d,k);
        if(!u){if(x<axis(n.lo,k)||x>axis(n.hi,k))return 0;continue;}
        double a=(axis(n.lo,k)-x)/u,b=(axis(n.hi,k)-x)/u;
        l=max(l,min(a,b));h=min(h,max(a,b));
        if(l>h)return 0;
    }
    if(n.right) {
        int r=direct(mesh,p,d,boxes,triangles,behind,idx+1);
        return r+direct(mesh,p,d,boxes,triangles,behind,n.right);
    }
    int count=0;
    for(int j=n.first;j<n.end;j++){++triangles;count+=hit3(mesh.t[j],p,d,behind);}
    return count;
}
// Bundle comparator uses full direction tests when a triangle crosses the
// receiver height and otherwise reduces to the angular bounding rectangle.
void packet3(const Mesh& mesh,V p,const Lamp& l,const array<V,K>& samples,Hits& hit,Stats3& w,int id=0) {
    auto& n=mesh.b[id];++w.bundleB;
    if(!l.cone(p,n))return;
    if(n.right){
        packet3(mesh,p,l,samples,hit,w,id+1);packet3(mesh,p,l,samples,hit,w,n.right);return;
    }
    long discard=0;
    for(int i=n.first;i<n.end;i++){
        auto& t=mesh.t[i];++w.bundleT;
        if(max({t[0].z,t[1].z,t[2].z})<=p.z)continue;
        int first=0,last=K;
        Bounds box;
        bool all=min({t[0].z,t[1].z,t[2].z})>p.z;
        if(all) {
            for(auto a:t)box.add(p+(a-p)*((H-p.z)/(a.z-p.z)));
            double lower=max(box.x,l.lo.x),upper=min(box.z,l.lo.x+2*sizeL);
            if(lower>upper||box.y>l.lo.y+2*sizeL||box.t<l.lo.y)continue;
            first=max(0,int((lower-l.lo.x)*K/(2*sizeL)));
            last=min(K,1+int((upper-l.lo.x)*K/(2*sizeL)));
        }
        for(int k=first;k<last;k++) {
            V v=samples[k];
            ++w.bundleS;
            if(all&&(v.x<box.x||v.x>box.z||v.y<box.y||v.y>box.t))continue;
            hit[k]+=hit3(t,p,v-p,discard);
        }
    }
}
struct Changes {
    Hits y{},x{};
    int edges=0;
    void add(V a,V b,V p,int jump,const Lamp& lamp,int site,Stats3& w,bool broken) {
        if(max(a.z,b.z)<=p.z){++w.below;return;}
        bool split=min(a.z,b.z)<=p.z;
        w.mixed+=split;
        if(broken&&split)return;
        // Homogeneous light coordinates in [0,1]². Never project a point
        // that is not in front of the receiver, even if its triangle is.
        auto lift=[&](V q){
            double t=(q.z-p.z)/(H-p.z);
            V v=((q-p)+(p-lamp.lo)*t)/(2*sizeL);
            return V{v.x,v.y,t};
        };
        V u=lift(a),v=lift(b);
        double first=0,last=1;
        auto clip=[&](double e,double f){
            if(e<0&&f<0){first=2;return;}
            if(e<0)first=max(first,e/(e-f));
            if(f<0)last=min(last,e/(e-f));
        };
        clip(u.x,v.x);clip(u.z-u.x,v.z-v.x);
        clip(u.y,v.y);clip(u.z-u.y,v.z-v.y);
        if(first>=last)return;
        ++w.passed;w.crossings+=split;
        ++edges;
        // Bottom crossing as a finite difference. Decide endpoints from
        // the original signed distances, not rounded clipped coordinates.
        if((u.y<=0)!=(v.y<=0)){
            V q=u+(v-u)*(u.y/(u.y-v.y));
            if(q.z>0&&q.x>=0&&q.x<q.z) {
                double t=q.x/q.z;
                int j=clamp(int(t*K),0,K-1);
                j+=(lamp.point(site,j).x-lamp.lo.x)<t*(2*sizeL);
                if(j<K)x[j]+=u.y<v.y?-jump:jump;
            }
        }
        auto div=[](V q){assert(q.z>0);return q/q.z;};
        V aa=div(u+(v-u)*first),bb=div(u+(v-u)*last);
        if(aa.x>bb.x){swap(aa,bb);jump=-jump;}
        int start=max(0,int(aa.x*K)),end=min(K,1+int(bb.x*K));
        for(int j=start;j<end;j++){
            ++w.tests;
            V s=(lamp.point(site,j)-lamp.lo)/(2*sizeL);
            if(s.x>=aa.x&&s.x<bb.x&&cross(bb-aa,s-aa).z>0) {
                y[j]+=jump;++w.updates;
            }
        }
    }
};

// Map p to (x/(H-z),y/(H-z),1/(H-z)). For a light point u,
// an edge point a and a receiver b share the same ray iff their first
// two coordinates differ by u*(r_a-r_b), r=1/(H-z). Bound all b in a
// fixed depth range at both endpoints. Only positive depth differences.
void scatter(const Scene& m,const Indexed& topo,const Wave& wave,const Lamp& lamp,
             array<Changes,S>& changes,Stats3& w,bool broken){
    vector<int> fixed;
    for(auto f:m.signs) {
        ++w.faces;
        double x=f.eval(lamp.lo+V{sizeL,sizeL,0}),d=sizeL*(abs(f.n.x)+abs(f.n.y));
        fixed.push_back(x>d?1:x< -d?-1:0);
    }
    for(int i=0;i<int(topo.mate.size());i++) {
        if(topo.mate[i]==Indexed::skip)continue;
        ++w.groups;
        int f=i/3,g=topo.mate[i];
        int a0=fixed[f],b0=g?(g>0?1:-1)*fixed[abs(g)-1]:0;
        if(a0&&g&&b0==-a0)continue;
        auto link=topo.edge(i);
        V a=m.v[link.a],b=m.v[link.b];
        if(1/(H-max(a.z,b.z))<=wave.near)continue;
        ++w.kept;
        Bounds box;
        // Unrestricted signs of (r_a-r_b) only enlarge this bound.
        for(auto v:{a,b})for(double r:{wave.near,wave.far}) {
            double z=1/(H-v.z);
            for(auto l:{lamp.lo,lamp.lo+V{2*sizeL,2*sizeL,0}})
                box.add(v*z-l*(z-r));
        }
        int x0=wave.idx(box.x),x1=wave.idx(box.z);
        for(int y=wave.idx(box.y);y<=wave.idx(box.t);y++)for(int x=x0;x<=x1;x++) {
            ++w.cells;
            for(int j=wave.head[x+Wave::B*y];j>=0;j=wave.link[j]) {
                ++w.candidates;
                V p=wave.sites[j];
                int jump=a0?a0:-m.signs[f].sign(p);
                if(g)jump+=b0?b0:(g>0?-1:1)*m.signs[abs(g)-1].sign(p);
                if(jump)changes[j].add(a,b,p,jump,lamp,j,w,broken);
            }
        }
    }
}
#include "chart.h"
int irregular(bool broken,bool shifted,bool depth) {
    auto draws=model::scene();
    Wave wave(draws.front().mesh);
    array<Chart,2> chart{Chart(wave,Lamp(0)),Chart(wave,Lamp(1))};
    if(shifted)cout<<"chart bytes per lamp "<<sizeof(Chart)<<"\n";
    auto ribbon=model::grid(1,1,[](int,int,double u,double v,model::V3& p,model::V3& n){
        p={-2.8+5.6*u,-1.5+3.2*v,.1+2.8*u};n={-.5,0,1};
    });
    draws.push_back({move(ribbon),.62f,model::Motion::Static,{}});
    Work setup;
    cout<<"draw faces pairs kept cells candidates below mixed clipped clippedMixed tests updates peak "
        "anchorBoxes anchorTris pointBoxes pointTris coneBoxes coneTris coneTests behind queries nonzero multi\n";
    auto actual=make_unique<Shots>(),estimated=make_unique<Shots>();
    for(size_t d=1;d<draws.size();d++){
        auto& draw=draws[d];
        Stats3 w;
        ChartCost cost;
        Indexed topo(draw.mesh,setup);
        int count=draw.kind==model::Motion::Static?1:poses;
        for(int f=0;f<count;f++){
            Scene m(draw,(49+f)/60.,setup);
            for(int edit:{0,1}) {
                Lamp lamp(edit);
                auto out=make_unique<array<Changes,S>>();
                scatter(m,topo,wave,lamp,*out,w,broken&&d==8);
                unique_ptr<Anchor3> anchor;
                unique_ptr<array<Changes,S>> other;
                if(shifted){
                    anchor=make_unique<Anchor3>(chart[edit],wave,m,topo,cost,depth);
                    other=make_unique<array<Changes,S>>();
                    relative(m,topo,wave,lamp,chart[edit],*anchor,*other,cost);
                }
                for(int i=0;i<S;i++) {
                    auto& change=(*out)[i];
                    w.peak=max(w.peak,change.edges);
                    V p=wave.sites[i];
                    int n=direct(m.bvh,p,lamp.lo-p,w.anchorB,w.anchorT,w.behind);
                    if(shifted) {
                        auto& t=(*other)[i];
                        if(anchor->counts[i]!=n||t.x!=change.x||t.y!=change.y){
                            cerr<<"FAIL lamp-relative draw "<<d+6<<" pose "<<f<<" edit "<<edit<<" site "<<i
                                <<" anchor "<<n<<" got "<<anchor->counts[i]<<" deltas "
                                <<(t.x!=change.x)<<" "<<(t.y!=change.y)<<"\n";
                            return 1;
                        }
                    }
                    std::array<V,K> q;
                    Hits fresh,got,batch{};
                    for(int j=0;j<K;j++){
                        n+=change.x[j];
                        got[j]=n+change.y[j];
                        q[j]=lamp.point(i,j);
                        fresh[j]=direct(m.bvh,p,q[j]-p,w.pointB,w.pointT,w.behind);
                        ++w.queries;w.nonzero+=fresh[j]>0;w.multi+=fresh[j]>1;
                    }
                    packet3(m.bvh,p,lamp,q,batch,w);
                    assert(batch==fresh);
                    if(got!=fresh){
                        int j=0;while(j<K&&fresh[j]==got[j])++j;
                        cerr<<"FAIL draw "<<d+6<<" pose "<<f<<" edit "<<edit<<" site "<<i
                            <<" sample "<<j<<" truth "<<fresh[j]<<" got "<<got[j]<<"\n";
                        return 1;
                    }
                    if(d<8)for(int k=f;k<(count==1?poses:f+1);k++){
                        (*actual)[k][edit][i].absorb(fresh,draw.opacity);
                        (*estimated)[k][edit][i].absorb(got,draw.opacity);
                    }
                }
            }
        }
        w.print(d==8?"ribbon":"draw"+to_string(d+6));
        if(shifted)cost.show(d+6);
    }
    cout<<"scratch "<<S*sizeof(Changes)<<" topology "<<setup.topology<<"\n";
    long codes=0,moved=0;
    for(int f=0;f<poses;f++)for(int i=0;i<S;i++) {
        V before;
        for(int edit:{0,1}) {
            V p=wave.sites[i];
            Lamp lamp(edit);
            auto shade=[&](const Transmission& tr){
                double sum=0;
                for(int j=0;j<K;j++){
                    V d=lamp.point(i,j)-p;
                    sum+=max(0.,dot(d,wave.normals[i]))*d.z*tr.t[j]/sq(dot(d,d));
                }
                return V{.15,.35,.9}*(sum*(160*4*sizeL*sizeL/(numbers::pi*K)));
            };
            auto a=shade((*actual)[f][edit][i]),b=shade((*estimated)[f][edit][i]);
            assert((bit_cast<array<uint64_t,3>>(a)==bit_cast<array<uint64_t,3>>(b)));
            auto display=[](V v){return each(Film{v,1}.code(),[](double x){return floor(x+.5);});};
            auto rgb=display(a);
            assert(length2(rgb-display(b))==0);codes+=3;
            if(edit)moved+=length2(rgb-before)>0;
            before=rgb;
        }
    }
    cout<<"PASS packed "<<codes<<" moved RGB "<<moved<<"/"<<S*poses<<"\n";
    return 0;
}
} // namespace
int main(int argc,char**argv) {
    if(argc!=2)return 2;
    string mode=argv[1];
    if(mode=="receivers"||mode=="wrongside")return irregular(mode=="wrongside",false,true);
    if(mode=="chart"||mode=="nodepth")return irregular(false,true,mode=="chart");
    return 2;
}
