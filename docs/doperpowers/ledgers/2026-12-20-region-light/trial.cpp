// The driver through the line before its main, unchanged at 448966de6.
#include "axis_control.inc"
#include "cone.h"

namespace relight {
// Independent top integration for material variants. The original high
// rule already includes the complete stock image. Replace only its lit
// top integral. The reference interpolates normalized endpoint normals.
struct TopPatch {
    const Camera& c;
    const Surface& s;
    V lo,hi;
    Pixel site;
    long& work;
    TopPatch(const Camera& camera,const Surface& material,int j,Pixel p,long& count)
        :c(camera),s(material),lo(s.normal({-edge,0,height},j)),
         hi(s.normal({edge,3,height},j)),site(p),work(count){}
    V at(XY pos)const{
        V ray=c.ray(site.first+pos.x,site.second+pos.y);
        double z=(height-c.eye.z)/ray.z;
        V p=c.eye+ray*z;
        double f=.5;
        if(s.mode==Bevel)f=.5*(1+p.x/edge);
        if(s.mode==Satin)f=p.y/3.;
        check(f>=-1e-7&&f<=1+1e-7,"sample outside top");
        ++work;
        return shade(s.m,normalize(lo*(1-f)+hi*f),normalize(ray)*(-1)).total();
    }
    V mean(XY a,XY b,XY d,int level)const{
        XY center=(a+b+d)*(1./3);
        if(level<0)return at(center);
        if(!level)return (at((a+center)*.5)+at((b+center)*.5)+at((d+center)*.5))*(1./3);
        XY e=(a+b)*.5,f=(b+d)*.5,g=(d+a)*.5;
        return (mean(a,e,g,level-1)+mean(e,b,f,level-1)+
                mean(g,f,d,level-1)+mean(e,f,g,level-1))*.25;
    }
};
struct Target {
    V high{},low{};
    double top=0;
    long shades=0;
};
struct Refs {
    array<Target,Modes> colors{};
    void integrate(const World& w,const Reference& ref,Pixel p,int j,OracleCost& work){
        auto full=ref.pixel(p,work);
        double mass=weight(j);
        for(auto& a:colors){
            a.high=a.high+full.high*mass;
            a.low=a.low+full.low*mass;
            a.top+=full.fraction[Top]*mass;
        }
        if(full.fraction[Top]==0)return;
        XY origin{double(p.first),double(p.second)};
        double total=0;
        for(auto& t:ref.triangles){
            if(t.label!=Top)continue;
            Ring a,b;
            a.push(t.a-origin);a.push(t.b-origin);a.push(t.c-origin);
            b.cut(a,[](XY q){return q.x;});
            a.cut(b,[](XY q){return 1-q.x;});
            b.cut(a,[](XY q){return q.y;});
            a.cut(b,[](XY q){return 1-q.y;});
            for(int k=1;k+1<a.count;k++){
                XY o=a.p[0],v=a.p[k],u=a.p[k+1],e=v-o,f=u-o;
                double area=.5*abs(e.x*f.y-e.y*f.x);
                if(!area)continue;
                total+=area;
                Surface base(w,Stock);
                TopPatch raw(ref.cam,base,j,p,colors[Stock].shades);
                V old=raw.mean(o,v,u,0),oldLow=raw.mean(o,v,u,-1);
                for(Mode mode:{Satin,Park,Sweep,Bevel}){
                    auto& dst=colors[mode];
                    Surface s(w,mode);
                    TopPatch current(ref.cam,s,j,p,dst.shades);
                    int level=mode==Bevel?(ref.cam.width==320?5:3):mode==Satin?0:1;
                    dst.high=dst.high+(current.mean(o,v,u,level)-old)*(mass*area);
                    dst.low=dst.low+(current.mean(o,v,u,level-1)-oldLow)*(mass*area);
                }
            }
        }
        check(abs(total-full.fraction[Top])<1e-9,"top clip disagrees");
    }
};
struct Error {
    int n=0,over=0,bytes=0;
    double sum=0,worst=0;
    int frame=0;
    Pixel pixel{};
    void add(int f,Pixel p,V out,V goal){
        ++n;
        V d=out-goal;
        double high=peak(d);
        check(isfinite(high),"non-finite delta");
        sum+=dot2(d);over+=high>1;bytes+=bytePeak(out,goal)>1;
        if(high>worst){worst=high;pixel=p;frame=f;}
    }
    double rms()const{return n?sqrt(sum/(3*n)):0.;}
    void print(const char* name)const{
        cout<<name<<" n="<<n<<" over1="<<over<<" byteOver1="<<bytes;
        if(n)cout<<" rms="<<rms()<<" peak="<<worst<<" at="<<frame<<":"
                 <<pixel.first<<","<<pixel.second;
        cout<<"\n";
    }
};
struct Policy {
    Error accepted,combined;
    int active=0,missed=0;
    void add(bool keep,int f,Pixel p,bool top,V once,V fallback,V goal){
        if(keep){
            accepted.add(f,p,once,goal);
            active+=top;
        }else if(peak(once-goal)<=1)++missed;
        combined.add(f,p,keep?once:fallback,goal);
    }
    void print(const char* key,long shades)const{
        cout<<key<<" acceptedTop="<<active<<" rejectedWithin1="<<missed
            <<" routedLights="<<shades<<" ";
        accepted.print("accepted");combined.print("withPoseFallback");
    }
};
struct Panel {
    Budget cost;
    Error once,poses,sensitivity;
    Policy veto,cert;
    long knots=0,reference=0,savedKnots=0,savedFilms=0,lostAccepts=0;
    int top=0,invalid=0;
    void add(int frame,Pixel p,const Target& target,const Decision& d){
        V goal=code(target.high),single=code(d.once),fallback=code(d.perPose);
        bool active=target.top>eps;
        top+=active;
        reference+=target.shades;
        once.add(frame,p,single,goal);poses.add(frame,p,fallback,goal);
        sensitivity.add(frame,p,code(target.low),goal);
        if(d.valid){
            check(inside(goal,d.display),"reference outside interval");
        }else ++invalid;
        check(!d.accept||peak(single-goal)<=1,"false interval acceptance");
        veto.add(!d.warn,frame,p,active,single,fallback,goal);
        cert.add(d.accept,frame,p,active,single,fallback,goal);
        if(d.warn){
            savedFilms+=d.valid;
            lostAccepts+=d.accept;
        }
    }
    void print(Mode mode)const{
        cout<<names[mode]<<" top="<<top<<" anchorLights="<<cost.lights
            <<" poseLights="<<cost.poseLights<<" commonLights="<<cost.reused
            <<" domains="<<cost.domains<<" bounds="<<cost.boxes
            <<" declinedDomain="<<invalid<<" filmBoxes="<<cost.transforms
            <<" lutKnots="<<knots<<" preVetoSaves="<<savedFilms<<","<<savedKnots
            <<" preVetoLostAccepts="<<lostAccepts<<" refTopShades="<<reference<<"\n";
        once.print("one");poses.print("perPose");
        veto.print("veto",cost.lights+cost.vetoFallback);
        cert.print("interval",cost.lights+cost.certFallback);
        sensitivity.print("spatialCheck");
    }
};
void trial(const World& w,int width){
    Panel panels[Modes];
    OracleCost reference;
    Display film;
    int separated=0;
    double gap=0;
    int worstFrame=0;
    Pixel worstSite{};
    V oldRef{},movingRef{},common{};
    for(int frame=50;frame<=52;frame++){
        axis::Frame g(frame,width);
        Guard guard(w,width,frame);
        vector<Camera> cs;
        cs.reserve(8);
        for(int j=0;j<8;j++)cs.emplace_back(w,width,frame+j/15.);
        vector<Reference> refs;
        for(auto& c:cs)refs.emplace_back(c,reference);
        V dark=shade(w.draws[2].m,{-1,0,0},{-1,0,0}).total();
        int n=0;
        for(const auto& [p,cells]:g.cells){
            if(!guard.accepts(p))continue;
            check(valid(cells),"unexpected invalid geometry");
            ++n;
            Decision output[Modes];
            for(Mode mode:{Stock,Satin,Park,Sweep,Bevel}){
                auto& panel=panels[mode];
                long before=film.knots;
                output[mode]=decide(w,cs,p,cells,Surface(w,mode),dark,film,panel.cost);
                panel.knots+=film.knots-before;
                if(output[mode].warn)panel.savedKnots+=film.knots-before;
            }
            // Construct the reference only after freezing all decisions.
            Refs sums;
            for(int j=0;j<8;j++)sums.integrate(w,refs[j],p,j,reference);
            for(Mode mode:{Stock,Satin,Park,Sweep,Bevel})
                panels[mode].add(frame,p,sums.colors[mode],output[mode]);
            check(peak(output[Park].once-output[Sweep].once)<1e-12,"different anchor");
            double delta=peak(code(sums.colors[Park].high)-code(sums.colors[Sweep].high));
            separated+=delta>2;
            if(delta>gap){
                gap=delta;worstFrame=frame;worstSite=p;
                oldRef=code(sums.colors[Park].high);movingRef=code(sums.colors[Sweep].high);
                common=code(output[Park].once);
            }
            if(frame==51&&width==320&&p==Pixel{109,174}){
                check(abs(code(output[Stock].once).y-152.8317348)<1e-5&&
                      abs(code(sums.colors[Stock].high).y-152.8084772)<1e-5,
                      "old green witness");
                for(Mode mode:{Stock,Satin,Park,Sweep,Bevel}){
                    auto& d=output[mode];
                    cout<<"witness "<<names[mode]<<" green="<<code(d.once).y<<","
                        <<code(d.perPose).y<<","<<code(sums.colors[mode].high).y
                        <<" veto="<<d.warn<<" proved="<<d.accept<<"\n";
                }
            }
        }
        constexpr int small[]={108,109,111},large[]={2992,3019,3050};
        check(n==(width==320?small:large)[frame-50],"different population");
        cout<<"support width="<<width<<" frame="<<frame<<" union="<<g.cells.size()
            <<" pieces="<<g.pieces<<" admitted="<<n<<"\n";
    }
    cout<<"width="<<width<<" identicalAnchorSeparatedOver2="<<separated<<" gap="<<gap
        <<" at="<<worstFrame<<":"<<worstSite.first<<","<<worstSite.second<<" common/park/sweep";
    for(V v:{common,oldRef,movingRef})cout<<" "<<v.x<<","<<v.y<<","<<v.z;
    cout<<"\n";
    reference.print("baseReference");
    for(Mode mode:{Stock,Satin,Park,Sweep,Bevel})panels[mode].print(mode);
    check(separated>0,"missing non-identifiability control");
    check(abs(panels[Stock].once.rms()-(width==320?.02518092045:.03466560618))<1e-7,
          "one vs area baseline changed");
    check(panels[Stock].cert.accepted.n>0,"vacuous enclosure");
}
}
int main()try{
    cout<<setprecision(10);
    axis::check();
    const World world;
    for(int width:{320,1920})relight::trial(world,width);
    cout<<"PASS controls; inspect interval selectivity, cost and fallback errors\n";
}catch(const std::exception& e){
    cerr<<"FAIL "<<e.what()<<"\n";return 1;
}
