// CPU model of ordered mesh instance emission. No device or engine code.
#include "raster.inc"
#include <tuple>
#include <stdexcept>
struct float2 {double x,y;};
#include "msaa.inc"

constexpr int steps=8;
struct Vec { double x,y,z; };
struct Mesh {vector<Vec> v;vector<array<int,3>> f;};
const Mesh shapes[]={
    {{{0,-1,0},{.75,0,0},{0,1,0},{-.75,0,0},{0,0,-.9},{0,0,.9}},
     {{0,1,4},{1,2,4},{2,3,4},{3,0,4},{1,0,5},{2,1,5},{3,2,5},{0,3,5}}},
    {{{-1,-.65,0},{1,0,0},{-1,.65,0},{-.48,0,-.25}},
     {{0,1,3},{3,1,2}}},
    {{{-1,-1,0},{1,-1,0},{1,1,0},{-1,1,0}},{{0,1,2},{0,2,3}}},
    {{{-1,-1,0},{1,-1,0},{0,1,0}},{{0,1,2}}}
};
struct Item {
    Vec pos;
    int mesh;
    bool glass,both,mirror;
    double radius,drift;
    U entity;
};
struct Box {double l,r,t,b,near,far;};
Box bounds(const Item& a){
    // Rotation about the view Z axis. Vertices are not necessarily unit length.
    double r=1.5*a.radius;
    return {a.pos.x-r-a.drift,a.pos.x+r+a.drift,a.pos.y-r,a.pos.y+r,a.pos.z-r,a.pos.z+r};
}
Box united(Box a,Box b){
    return {min(a.l,b.l),max(a.r,b.r),min(a.t,b.t),max(a.b,b.b),min(a.near,b.near),max(a.far,b.far)};
}
constexpr double shutter=1./8;
struct View {
    double x,y,bar;
    int width,height;
    View(int w,int s,int kind):width(w),height(w*9/16){
        double t=s*shutter;
        x=kind?1.3*(t-.5):.06*t;y=kind?.15*cos(6*t):0;
        // The screen moves out and returns. A stale first/last union
        // doesn't conservatively bound the intervening visibility.
        bar=kind?-.28*cos(6.283185307179586*t):3;
    }
    P point(Vec p)const{
        assert(p.z>.1);
        return {llround(unit*(width*.5+height*(p.x-x)/p.z)),
                llround(unit*(height*.5+height*(p.y-y)/p.z)),1/p.z};
    }
};
constexpr double halfW=.32,halfH=.36,wallDepth=4.;
struct Sweep {
    double x0,x1,y0,y1,l,r,pad;
    explicit Sweep(View v):x0(v.x),x1(v.x),y0(v.y),y1(v.y),l(v.bar),r(v.bar),pad(2.1/v.height){}
    void include(View v){
        x0=min(x0,v.x);x1=max(x1,v.x);y0=min(y0,v.y);y1=max(y1,v.y);
        l=min(l,v.bar);r=max(r,v.bar);
    }
    // -2: wholly off screen; -1: hidden behind an opaque rectangle
    // in ALL included poses; +1: certainly admitted; 0: unresolved.
    int test(Box q,bool wall=true)const{
        if(!(q.near>.1 && q.far>=q.near))return 0;
        auto lo=[&](double a){return min(a/q.near,a/q.far)-pad;};
        auto hi=[&](double a){return max(a/q.near,a/q.far)+pad;};
        double a=lo(q.l-x1),b=hi(q.r-x0),c=lo(q.t-y1),d=hi(q.b-y0);
        if(b< -8./9||a>8./9||d<-.5||c>.5)return -2;
        if(wall && q.near>wallDepth+.01 && a>r-halfW && b<l+halfW && c> -halfH && d<halfH)return -1;
        if(a> -8./9 && b<8./9 && c>-.5 && d<.5 &&
           (!wall||q.far<wallDepth||b<l-halfW||a>r+halfW||d< -halfH||c>halfH))return 1;
        return 0;
    }
};
struct Scene {
    int kind,w,h;
    vector<Item> items;
    vector<Box> leaves,groups;
    vector<View> views;
    Scene(int k,int width):kind(k),w(width),h(width*9/16){
        for(int s=0;s<steps;s++)views.emplace_back(w,s,k);
        int nx=k?64:32,ny=k?32:16;
        for(int i=0;i<nx*ny;i++){
            int j=k==2?(i*733)%(nx*ny):i;
            int x=j%nx,y=j/nx;
            double pitch=k==4?.13:k?.27:.22;
            double dx=(x-(nx-1)*.5)*pitch,dy=(y-(ny-1)*.5)*pitch;
            int mesh=k==3?i%2:(j/128)%2;
            bool glass=k==3?bool((j/32)%2):j%4==1;
            items.push_back({{dx,dy,6.5+.48*((j/64)%5)},mesh,glass,k==3?false:(j/16)%5==2,
                j%3==1,.124,(k && j%11==0)?.39:0.,U(j%79?101+j*13:0)});
        }
        // A, B, A at identical depth. Regrouping opaque draws by mesh
        // changes the winner. A zero-alpha layer must not steal the pick.
        for(int i=0;i<4;i++)items.push_back({{-1,-.45,3.5},i==1?3:2,i==3,false,false,.2,0.,U(9000+i)});
        for(auto a:items)leaves.push_back(bounds(a));
        for(size_t i=0;i<items.size();i+=8){
            Box b=leaves[i];
            for(size_t j=i+1;j<min(i+8,items.size());j++)b=united(b,leaves[j]);
            groups.push_back(b);
        }
    }
};
struct Costs {
    I off=0,hide=0,scope=0,leaves=0,pose=0,maskRuns=0,stable=0,transient=0,all=0;
    I vis=0,groupPose=0,groupLeaf=0,hit=0,reveal=0,noEnds=0,blocked=0,screen=0,first=0;
    I mirrored=0,two=0,tie=0,tiesLost=0,wrongSide=0,wrongPick=0,dirty=0;
};
vector<U> select(const Scene& a,Costs& c){
    Sweep total(a.views.front());for(auto v:a.views)total.include(v);
    vector<U> masks;
    for(size_t g=0;g<a.groups.size();g++){
        int shared=total.test(a.groups[g]);++c.scope;
        for(auto v:a.views){
            ++c.groupPose;
            int r=Sweep(v).test(a.groups[g]);
            if(!r)c.groupLeaf+=min(g*8+8,a.items.size())-g*8;
            else for(size_t j=g*8;j<min(g*8+8,a.items.size());j++)
                assert((r>0)==(Sweep(v).test(a.leaves[j])>=0));
        }
        for(size_t i=g*8;i<min(g*8+8,a.items.size());i++){
            int h=shared;
            if(!h){++c.leaves;h=total.test(a.leaves[i]);}
            U m=0;
            for(int s=0;s<steps;s++){
                Sweep v(a.views[s]);
                int oracle=v.test(a.leaves[i]);
                ++c.all;c.off+=oracle==-2;c.hide+=oracle==-1;
                bool keep=h?h>0:(++c.pose,v.test(a.leaves[i])>=0);
                assert(keep==(oracle>=0));
                if(keep)m|=1u<<s;
            }
            c.stable+=m==255;c.transient+=m!=0 && m!=255;c.vis+=popcount(m);
            if(masks.empty()||masks.back()!=m)++c.maskRuns;
            masks.push_back(m);
        }
    }
    return masks;
}
using IDs=vector<int>;
struct Run {int first,step,count,mesh;bool both,glass;};
struct Plan {
    vector<Run> runs;
    vector<uint16_t> map;
    I scattered=0,triangle=0,indices=0,visits=0;
    void submit(const Scene& a,const IDs& ids,int mode){
        // 0 contiguous, 1 arithmetic subsequences, 2 hybrid,
        // 3 hybrid with double-sided flag moved into each draw record.
        for(int b=0;b<int(ids.size());){
            ++visits;Item t=a.items[ids[b]];
            int e=b+1,step=1;bool affine=true;
            while(e<int(ids.size())){
                ++visits;auto& u=a.items[ids[e]];
                if(u.mesh!=t.mesh||u.glass!=t.glass||(mode!=3 && t.both!=u.both))break;
                int d=ids[e]-ids[e-1];
                if(mode && e==b+1)step=d;
                if(d!=step){
                    if(mode<2)break;
                    affine=false;
                }
                ++e;
            }
            int base=ids[b];
            if(!affine){
                base=map.size();step=0;
                for(int j=b;j<e;j++)map.push_back(ids[j]);
                indices+=3*shapes[t.mesh].f.size()*(e-b);++scattered;
            }
            runs.push_back({base,step,e-b,t.mesh,t.both,t.glass});
            triangle+=shapes[t.mesh].f.size()*(e-b);
            b=e;
        }
        IDs expanded;
        for(auto r:runs)for(int local=0;local<r.count;local++){
            int index=r.step?r.first+local*r.step:map.at(r.first+local);
            auto u=a.items.at(index);
            assert(u.mesh==r.mesh && u.glass==r.glass && (mode==3||u.both==r.both));
            expanded.push_back(index);
        }
        assert(expanded==ids);
    }
    IDs expand()const{
        IDs out;
        for(auto r:runs)for(int j=0;j<r.count;j++)out.push_back(r.step?r.first+j*r.step:map.at(r.first+j));
        return out;
    }
};
IDs sequence(const Scene& a,const vector<U>& m,U filter){
    IDs ids;
    for(bool glass:{false,true})for(int j=0;j<int(m.size());j++)
        if((m[j]&filter) && a.items[j].glass==glass)ids.push_back(j);
    return ids;
}
struct Work {
    I calls=0,listed=0,read=0,tri=0,mapped=0,peak=0,rows=0,visits=0;
    void charge(const Plan& p,int times=1){
        visits+=p.visits;calls+=p.runs.size()*times;listed+=p.map.size();read+=p.indices*times;
        tri+=p.triangle*times;mapped+=p.scattered*times;peak=max(peak,I(p.map.size()));
        for(auto r:p.runs)rows+=r.count;
    }
    void show(const char* name){
        cout<<name<<" calls "<<calls<<" triangles "<<tri<<" plannedInstances "<<rows
            <<" plannerVisits "<<visits<<" tableRuns "<<mapped<<" tableBytes "<<2*listed<<" peakTable "<<2*peak
            <<" pullMapReads "<<read<<endl;
    }
};
struct Hit {
    float depth;
    int id;
    U colour;
    bool operator==(const Hit&)const=default;
};
struct Lane {
    Hit opaque{};
    vector<Hit> layers;
};
struct Frame {
    vector<Lane> lane;
    vector<bool> touched;
    explicit Frame(const Scene& a):lane(4*a.w*a.h),touched(a.items.size()){}
};
// Diagnostic display-linear material. Three bytes, alpha, with an
// explicit back-side difference to expose incorrect mirror handling.
U pigment(int id,int face,bool back,float alpha){
    U base=U(id*113+face*37+back*71);
    return (base&255)|(((base*7)&255)<<8)|(((base*31)&255)<<16)|(U(alpha*255)<<24);
}
void put(const Scene& a,Frame& frame,Tri t,int index,int face,bool both,bool mirror,bool glass){
    I area=edge(t[0],t[1],t[2]);
    if(!area)return;
    bool back=(area<0)!=mirror;
    if(back && !both)return;
    if(area<0){swap(t[1],t[2]);area= -area;}
    int lo=int(max(I(0),down(min({t[0].y,t[1].y,t[2].y}),unit)));
    int hi=int(min(I(a.h),down(max({t[0].y,t[1].y,t[2].y}),unit)+1));
    const int id=index+1; // panel = 0, mesh ordinals begin at 1
    U colour=pigment(id,face,back,glass?(id==int(a.items.size())?0:.43f):1.f);
    for(int y=lo;y<hi;y++)for(int k=0;k<4;k++){
        auto run=scan(t,y,k,a.w);
        for(int x=run.l;x<run.r;x++){
            P p{x*unit+dx[k],y*unit+dy[k],0};
            float z=float((edge(t[1],t[2],p)*t[0].iz+edge(t[2],t[0],p)*t[1].iz+
                           edge(t[0],t[1],p)*t[2].iz)/area);
            auto& v=frame.lane[4*(y*a.w+x)+k];
            Hit h{z,id,colour};
            if(index>=0)frame.touched[index]=true;
            if(!glass){
                if(!v.opaque.colour||z>=v.opaque.depth)v.opaque=h;
            }else if(z>v.opaque.depth || (z==v.opaque.depth && id>v.opaque.id))
                v.layers.push_back(h);
        }
    }
}
Frame raster(const Scene& a,int s,const IDs& ids,bool forgetMirror=false){
    View v=a.views[s];
    Frame f(a);
    auto wall=[&](int u,int w){
        return P{llround(unit*(a.w*.5+a.h*(v.bar+u*halfW))),
                 llround(unit*(a.h*.5+a.h*w*halfH)),1/wallDepth};
    };
    P l=wall(-1,-1),r=wall(1,-1),b=wall(1,1),d=wall(-1,1);
    put(a,f,{l,r,b},-1,0,true,false,false);
    put(a,f,{l,b,d},-1,0,true,false,false);
    for(int j:ids){
        auto t=a.items[j];auto& m=shapes[t.mesh];
        double u=s*shutter,angle=t.mesh>=2?0:j*.74+u;
        double c=cos(angle),b=sin(angle);
        vector<P> pts;
        for(auto p:m.v){
            if(t.mirror)p.x=-p.x;
            pts.push_back(v.point({t.pos.x+t.drift*sin(6.28*u+j)+t.radius*(c*p.x-b*p.y),
                t.pos.y+t.radius*(b*p.x+c*p.y),t.pos.z+t.radius*p.z}));
        }
        int face=0;
        for(auto tri:m.f)put(a,f,{pts[tri[0]],pts[tri[1]],pts[tri[2]]},j,face++,t.both,!forgetMirror && t.mirror,t.glass);
    }
    for(auto& l:f.lane){
        sort(l.layers.begin(),l.layers.end(),[](Hit x,Hit y){
            return tie(x.depth,x.id,x.colour)>tie(y.depth,y.id,y.colour);
        });
        l.layers.erase(unique(l.layers.begin(),l.layers.end(),[](Hit x,Hit y){
            return x.depth==y.depth && x.id==y.id;
        }),l.layers.end());
    }
    return f;
}
int pick(const Lane& v){
    for(auto h:v.layers)if(h.colour>>24)return h.id;
    return v.opaque.colour?v.opaque.id:-1;
}
U entity(const Scene& a,int slot,bool renumber=false){
    if(slot<0)return 0;
    U id=slot?a.items.at(slot-1).entity:7;
    return id?id+renumber:0;
}
array<float,3> resolve(const Lane& v){
    array<float,3> c{};float t=1;
    auto add=[&](U p){
        float alpha=(p>>24)/255.f;
        for(int j=0;j<3;j++)c[j]+=t*alpha*float((p>>(8*j))&255)/255.f;
        t*=1-alpha;
    };
    for(auto h:v.layers)add(h.colour);
    add(v.opaque.colour?v.opaque.colour:0xff131217);
    return c;
}
U display(array<float,3> c){
    U out=0;
    for(int k=0;k<3;k++){
        float a=clamp(c[k],0.f,1.f);
        out|=U(lround(255*(a<=.0031308f?12.92f*a:1.055f*pow(a,1/2.4f)-.055f)))<<(8*k);
    }
    return out;
}
void compare(const Scene& a,int s,const Frame& ref,const Frame& test,const vector<U>& masks,
             Costs& w,vector<array<float,3>>& p,vector<array<float,3>>& q){
    vector<bool> live(a.items.size());
    for(int j=0;j<int(ref.lane.size());j++){
        auto& x=ref.lane[j];auto& y=test.lane[j];
        assert(x.opaque==y.opaque && x.layers==y.layers);
        auto use=[&](Hit h){
            if(!h.id)return;
            live[h.id-1]=true;++w.hit;
            auto t=a.items[h.id-1];
            w.mirrored+=t.mirror;w.two+=t.both;
        };
        use(x.opaque);for(auto h:x.layers)use(h);
        if(!(j%4)){
            int slot=pick(x);
            assert(slot==pick(y));
            if(!s && slot>0){
                ++w.first;
                assert(entity(a,slot)==entity(a,pick(y)));
                w.wrongPick+=entity(a,slot)!=entity(a,slot,true);
                if(slot==int(a.items.size())-1)++w.tie;
            }
        }
        auto o=resolve(x),z=resolve(y);
        for(int k=0;k<3;k++){
            p[j/4][k]+=o[k]/32;q[j/4][k]+=z[k]/32;
        }
    }
    for(size_t i=0;i<masks.size();i++){
        if(live[i]){
            assert(masks[i]&(1u<<s));
            w.reveal+=!(masks[i]&1);w.noEnds+=!(masks[i]&129);
            ++w.screen;
        }
        if(ref.touched[i] && !(masks[i]&(1u<<s))){
            assert(Sweep(a.views[s]).test(a.leaves[i])==-1 && !live[i]);
            ++w.blocked;
        }
    }
}
void run(int kind,int width){
    Scene a(kind,width);Costs w;
    auto m=select(a,w);
    auto all=sequence(a,vector<U>(m.size(),255),255);
    auto unitedIDs=sequence(a,m,255);
    Plan reuse;reuse.submit(a,unitedIDs,2);
    Work costs[4],common,none;common.charge(reuse,steps);
    Plan global;global.submit(a,all,2);none.charge(global,steps);
    vector<array<float,3>> pixels(a.w*a.h),out(pixels.size());
    I shortages=0,backup=0,freshTri=0,unculled=0,unchanged=0,visible=0,handoffs=0;
    IDs prior;
    for(int j:all)unculled+=shapes[a.items[j].mesh].f.size()*steps;
    for(int s=0;s<steps;s++){
        IDs current=sequence(a,m,1u<<s);
        unchanged+=current==prior;
        prior=current;
        IDs filtered;
        for(int id:reuse.expand())if(m[id]&(1u<<s))filtered.push_back(id);
        assert(filtered==current);
        for(int j:current)freshTri+=shapes[a.items[j].mesh].f.size();
        visible+=current.size();
        Plan commands[4];
        for(int k=0;k<4;k++){
            commands[k].submit(a,current,k);costs[k].charge(commands[k]);
        }
        // Whole pose fallback: simulate one u16 short after planning.
        // No partial map may escape. The direct stride list has no table.
        if(!commands[2].map.empty()){
            auto cap=commands[2].map.size()-1;
            auto& accepted=commands[2].map.size()>cap?commands[1]:commands[2];
            assert(accepted.map.empty() && accepted.expand()==current);
            ++shortages;backup+=accepted.runs.size();
        }
        Frame ref=raster(a,s,all);
        {
            Frame candidate=raster(a,s,commands[2].expand());
            compare(a,s,ref,candidate,m,w,pixels,out);
        }
        // The straight union does no per-step visibility recheck.
        {
            auto f=raster(a,s,reuse.expand());
            for(size_t j=0;j<f.lane.size();j++){
                auto& x=ref.lane[j];auto& y=f.lane[j];
                assert(x.opaque==y.opaque && x.layers==y.layers);
            }
        }
        if(!s){
            auto broken=current;
            stable_sort(broken.begin(),broken.end(),[&](int i,int j){
                auto b=a.items[i],c=a.items[j];
                return tie(b.glass,b.mesh)<tie(c.glass,c.mesh);
            });
            auto bad=raster(a,s,broken);
            auto flip=raster(a,s,current,true);
            for(size_t j=0;j<bad.lane.size();j+=4){
                w.tiesLost+=pick(bad.lane[j])!=pick(ref.lane[j]);
                w.wrongSide+=flip.lane[j].opaque!=ref.lane[j].opaque||flip.lane[j].layers!=ref.lane[j].layers;
            }
            for(auto r:commands[2].runs)for(int k=0;k<r.count;k++){
                int j=r.step?r.first+r.step*k:commands[2].map[r.first+k];
                handoffs+=entity(a,j+1)!=entity(a,k+1);
            }
        }
    }
    for(size_t i=0;i<out.size();i++){
        assert(pixels[i]==out[i] && display(pixels[i])==display(out[i]));
        w.dirty+=display(out[i])!=display({23/255.f,18/255.f,19/255.f});
    }
    assert(visible==w.vis && w.first && w.wrongPick && w.tiesLost && w.tie && w.wrongSide && handoffs);
    if(kind)assert(w.reveal && w.blocked && w.noEnds);
    if(kind==4||!kind)assert(!w.off);
    cout<<"case "<<kind<<" width "<<width<<" tests "<<w.all<<" groups "<<w.scope
        <<" freshGroup "<<w.groupPose<<" freshGroupLeaf "<<w.groupLeaf<<" sweptItems "<<w.leaves<<" perPose "<<w.pose<<" off "<<w.off<<" hidden "<<w.hide
        <<" hostVisible "<<w.vis<<" live "<<w.screen<<" coveredCulled "<<w.blocked<<endl;
    cout<<"stable "<<w.stable<<" transient "<<w.transient<<" union "<<unitedIDs.size()
        <<" maskRuns "<<w.maskRuns<<" sameList "<<unchanged<<" unculledTriangles "<<unculled
        <<" short "<<shortages<<" backupCalls "<<backup<<" hostTriangles "<<freshTri<<" staleLoss "<<w.reveal<<" endpointLoss "<<w.noEnds<<endl;
    cout<<"samples "<<w.hit<<" mirrored "<<w.mirrored<<" twoSided "<<w.two<<" picks "<<w.first
        <<" renamed "<<w.wrongPick<<" localIdWrong "<<handoffs<<" tieWinner "<<w.tie
        <<" reorderedPickLoss "<<w.tiesLost<<" ignoreMirror "<<w.wrongSide<<" inkPixels "<<w.dirty<<endl;
    costs[0].show("direct");costs[1].show("stride");costs[2].show("hybrid");costs[3].show("flags");
    common.show("union");none.show("noCull");
}
#ifndef MIXED_RUNS
int main(){
    check();
    for(int i=0;i<4;i++)assert(dx[i]==kSamplePos4[i].x*unit && dy[i]==kSamplePos4[i].y*unit);
    Sweep v(View(320,0,1));
    assert(!v.test({-2,2,-2,2,-1,4}));
    assert(v.test({-1,0,-.1,.1,4,4})>=0);
    for(int k=0;k<5;k++)run(k,320);
    run(1,960);
    cout<<"OK"<<endl;
}
#endif
