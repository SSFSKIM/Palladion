// Alternate colour estimator, not a patch to card coverage or picking.
#include "geometry.h"

constexpr P sample4[]={{.375,.125},{.875,.375},{.125,.625},{.625,.875}};
enum Arm{Whole,Point,Product,Quarter,Mixed,Joint,Reference,N};
using V=array<double,N>;
struct Count {
    I pixels=0,occupied=0,mixed=0,front=0,rare=0,miss=0,hidden=0,pick=0,pickLeak=0;
    I noLane=0,reveal=0,lost=0,plan=0,peak=0,steps=0;
    I splitEdges=0,frontTests=0,shapeTests=0,overlay=0,precut=0,binned=0,full=0;
    double agreement=0,range=0;
    void show() const{
        cout<<"pixels "<<pixels<<" occupied "<<occupied<<" mixed4 "<<mixed<<" edge "<<front
            <<" partialBoth "<<rare<<" missed4 "<<miss<<" hidden "<<hidden
            <<" openingPick "<<pick<<" zeroJointPick "<<pickLeak<<endl;
        cout<<"noLane "<<noLane<<" visibleNoLane "<<reveal<<" clearMiss "<<lost
            <<" poses "<<steps<<" hullVertices "<<plan<<" maxVertices "<<peak<<endl;
        cout<<"glyphVisits "<<shapeTests<<" work4quarter "<<splitEdges<<" classify "<<frontTests
            <<" extraRare "<<overlay<<" preclip "<<precut<<" rasterHidden "<<binned<<" eagerPixel "<<full
            <<" agreement "<<agreement<<" range "<<range<<endl;
    }
};
// Independent blocker test: ray/box intervals, stopped at the card plane.
// Camera coordinates tangent, radial toward the eye, vertical. Ray parameter
// is forward depth, with camera at radial 7.5 and height 3.2.
bool ray(const Orbit& o,P p){
    double a=7.5/hypot(7.5,2.),b=2/hypot(7.5,2.);
    double q=p.x/o.scale,d=-a+b*p.y/o.scale,z=-b-a*p.y/o.scale;
    double lo=0,hi=-7.5/d;
    auto slab=[&](double from,double dir,double l,double h){
        if(!dir){if(from<l||from>h)hi=-1;return;}
        double x=(l-from)/dir,y=(h-from)/dir;
        lo=max(lo,min(x,y));hi=min(hi,max(x,y));
    };
    slab(7.5*o.c,d*o.c-q*o.s,-.02,.02);
    slab(7.5*o.s,d*o.s+q*o.c,-.02,.02);
    slab(3.2,z,0,3);
    return lo<hi;
}
int blockerRelation(const Poly& polygon,const Poly& square,I& tests){
    bool full=true;
    auto a=polygon.back();
    for(auto b:polygon){
        int in=0;
        for(auto q:square)in+=side(a,b,q)>=0;
        tests+=4;
        if(!in)return -1; // definitely disjoint
        full&=in==4;
        a=b;
    }
    return full?1:0; // grazing contact also requests clipping
}
double code(double x){
    x=clamp(x,0.,1.);
    return round(255*(x<=.0031308?12.92*x:1.055*pow(x,1./2.4)-.055));
}
struct Stat {
    I n=0,adj=0,changed=0;
    double sum=0,delta=0,peak=0,jump=0;
    void put(double err,double prev,bool first){
        ++n;changed+=abs(err)>1;sum+=err*err;peak=max(peak,abs(err));
        if(!first){++adj;delta+=(err-prev)*(err-prev);jump=max(jump,abs(err-prev));}
    }
    void show(int i)const{
        cout<<"arm "<<i<<" codes "<<n<<" rms "<<sqrt(sum/n)<<" peak "<<peak
            <<" over1 "<<changed<<" adjacentRms "<<sqrt(delta/adj)<<" jump "<<jump<<endl;
    }
};
struct Series {
    vector<V> prev;
    vector<double> truth;
    Stat stats[N]{};
    Count count;
    double gain=0;
    int glyph=-1,frame=0,x=0,y=0;
    void end(V v,int i,int k,int j,int id,int tick){
        double t=code(v[Reference]/8);
        truth.push_back(v[Reference]/8);
        for(int n=0;n<N;n++){
            double err=code(v[n]/8)-t;
            stats[n].put(err,prev[i][n],!tick);
            prev[i][n]=err;
            if(n==Product && abs(err)>gain){
                gain=abs(err);glyph=id;frame=tick;x=k;y=j;
            }
        }
    }
    void show()const{
        count.show();
        for(int i=0;i<Reference;i++)stats[i].show(i);
        cout<<"productWitness glyph "<<glyph<<" tick "<<frame<<" x "<<x<<" y "<<y<<endl;
    }
};
void study(Series& run,const Shape& glyph,int width,int id){
    double left=1e9,right=-1e9;
    for(auto& ring:glyph)for(auto p:ring){left=min(left,p.x);right=max(right,p.x);}
    double center=(left+right)*.5;
    int r=width==1920?10:4;
    int base=int(floor(Orbit(width,7).screen(0,2.75,0).y));
    int top=base-4*r,bottom=base+2*r;
    int size=2*r*(bottom-top);
    run.prev.assign(size,V{});
    auto& w=run.count;
    for(int tick=0;tick<5;tick++){
        vector<V> shutter(size);
        for(int k=0;k<8;k++){
            double time=tick+k/16.;
            Orbit orbit(width,7+time);
            // Slide the glyph relative to the card centre, in outline units.
            auto g=orbit.project(glyph,center,2*(time-2));
            auto fg=orbit.foreground();
            ++w.steps;w.plan+=fg.size();w.peak=max(w.peak,I(fg.size()));
            auto hidden=clip(g,fg,&w.precut); // independent order of intersections
            for(int y=top;y<bottom;y++){
                Poly band=box(-r,y,2*r,1);
                auto a=clip(g,band,&w.shapeTests);
                auto b=clip(hidden,band,&w.binned);
                for(int x=-r;x<r;x++){
                    auto sq=box(x,y);
                    auto p=clip(a,sq,&w.shapeTests);
                    double gross=mass(p);
                    double ref=gross-mass(clip(b,sq,&w.binned));
                    w.range=max({w.range,-ref,gross-1.,ref-gross});
                    ++w.pixels;
                    if(gross<1e-12){assert(abs(ref)<1e-8);continue;}
                    ++w.occupied;
                    double samples=0,point=0,quarter=0;
                    bool opening=false;
                    for(int l=0;l<4;l++){
                        auto s=sample4[l];auto q=s+P{double(x),double(y)};
                        bool clear=!inside(fg,q);
                        assert(ray(orbit,q)==!clear);
                        if(!clear)continue;
                        samples+=.25;
                        point+=winding(p,q)!=0?.25:0;
                        quarter+=mass(clip(p,box(x+(s.x>.5?.5:0),y+(s.y>.5?.5:0),.5,.5),&w.splitEdges));
                        if(!l && !k && gross>=1./16384)opening=true;
                    }
                    // Colour witnesses do not replace the stored opening pick.
                    w.pick+=opening;
                    w.pickLeak+=opening && ref<1e-10;
                    bool mixed=samples>0 && samples<1;
                    w.mixed+=mixed;
                    double eager=gross-mass(clip(p,fg,&w.full));
                    assert(abs(eager-ref)<1e-8);
                    double visible=gross;
                    int test=blockerRelation(fg,sq,w.frontTests);
                    if(test==1)visible=0;
                    if(!test){
                        ++w.front;
                        auto overlap=signedArea(clip(sq,fg,&w.overlay));
                        if(gross>=1-1e-12)visible=1-overlap;
                        else{
                            ++w.rare;
                            visible-=mass(clip(p,fg,&w.overlay));
                        }
                    }
                    w.agreement=max(w.agreement,abs(visible-ref));
                    assert(abs(visible-ref)<1e-8);
                    double whole=gross*samples;
                    w.miss+=!mixed && abs(whole-ref)>1e-6;
                    w.noLane+=samples==0;
                    w.reveal+=samples==0 && ref>1e-6;
                    w.lost+=samples==1 && gross-ref>1e-6;
                    w.hidden+=ref<1e-10 && whole>1e-6;
                    double block=signedArea(clip(sq,fg));
                    V v{whole,point,gross*(1-block),quarter,mixed?eager:whole,visible,ref};
                    auto& dst=shutter[(y-top)*(2*r)+x+r];
                    for(int j=0;j<N;j++)dst[j]+=v[j];
                }
            }
        }
        for(int j=0;j<size;j++)run.end(shutter[j],j,j%(2*r)-r,top+j/(2*r),id,tick);
    }
}
void controls(){
    auto unit=box(0,0),left=box(0,0,.5,1),right=box(.5,0,.5,1);
    for(auto b:{left,right}){
        int open=0;
        for(auto p:sample4)open+=!inside(b,p);
        assert(open==2);
        double ref=mass({left})-mass({clip(left,b)});
        assert(ref==(b==left?0:.5) && code(.25)==137 && code(.5)==188);
    }
    // Same four decisions and open fraction, different remaining ink.
    auto tiny=box(.45,.45,.1,.1);
    for(auto p:sample4)assert(!inside(tiny,p));
    assert(abs(mass({clip(unit,tiny)})-.01)<1e-12);
    cout<<"controls black 0 white 188 product 137 hidden 0.01"<<endl;
}
void jointStudy(){
    controls();
    for(int width:{320,1920}){
        Series coarse,refined;
        for(int pieces:{12,36}){
            auto glyphs=readGlyphs(pieces);
            auto& t=pieces==12?coarse:refined;
            for(int id=0;id<int(glyphs.size());id++)study(t,glyphs[id],width,id);
            cout<<"width "<<width<<" subdivisions "<<pieces<<endl;
            t.show();
            assert(t.stats[Joint].peak==0 && t.count.range<1e-7 && t.count.miss>0);
        }
        assert(coarse.truth.size()==refined.truth.size());
        double linear=0,packed=0;
        for(size_t i=0;i<coarse.truth.size();i++){
            double a=coarse.truth[i],b=refined.truth[i];
            linear=max(linear,abs(a-b));packed=max(packed,abs(code(a)-code(b)));
        }
        cout<<"refinement maxLinear "<<linear<<" maxCodes "<<packed<<endl;
    }
}
#ifndef SUPPORT_STUDY
int main(){jointStudy();cout<<"OK"<<endl;}
#endif
