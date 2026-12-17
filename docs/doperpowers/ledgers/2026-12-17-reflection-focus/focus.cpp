// FOCUS1. A surface mark and a reflected light may share the entire
// pinhole field. A single opaque plane, no disocclusion, no time samples.
#include "../2026-12-17-shot-ggx/film.h"

constexpr double K=1200,R=30,edge=-.5;
constexpr int W=68;
struct P {
    double x,y;
    P operator+(P b)const{return {x+b.x,y+b.y};}
    P operator*(double b)const{return {x*b,y*b};}
};
constexpr V pole{0,0,1};
double spec(V v,double r){
    return shade(Material{{},{},1,r},pole,v,pole).spec.x;
}
struct Profile {
    double r,scale,focal;
    explicit Profile(double r,double focal=K):r(r),scale(6/spec(pole,r)),focal(focal){}
    double operator()(P p)const{return scale*spec(normalize({-p.x,-p.y,focal}),r);}
};
V radiance(double print,double lamp){return {.02+print,.02,.02+lamp};}
V film(V y){return Film{y,1}.code();}
V bytes(V y){return each(y,[](double x){return floor(x+.5);});}

// Independent checks: centre of a disk via uniform area and direct 3D
// rays from the lens to the focal plane (plane normal points to camera).
void rayCheck(const Profile& g){
    double err=0;
    for(double f:{.125,.5,1.})for(P p:{P{0,0},P{8,16},P{-22,4}})
        for(P a:{P{0,0},P{18,-21},P{-7,11}}){
            V o{a.x/K,a.y/K,0},focal{p.x/(K*f),p.y/(K*f),-1/f};
            V d=normalize(focal-o),hit=o+d*(-1/d.z);
            P s=p+a*(1-f),q=p+a*(-f);
            assert(abs(hit.x*K-s.x)<1e-12&&abs(hit.y*K-s.y)<1e-12);
            err=max(err,abs(spec(d*(-1),g.r)*g.scale-g(q)));
        }
    cout<<"rayPeak "<<err<<endl;
    assert(err<1e-8);
}
struct Node{double x,w;};
vector<Node> legendre(int n){
    vector<Node> rule;
    for(int i=0;i<n;i++){
        double z=cos(kPi*(i+.75)/(n+.5)),dp=0;
        for(int it=0;it<16;it++){
            double p=1,q=0;
            for(int j=1;j<=n;j++){
                double t=q;q=p;p=((2*j-1)*z*q-(j-1)*t)/j;
            }
            dp=n*(q-z*p)/(1-z*z);
            if(abs(p/dp)<2e-16)break;
            z-=p/dp;
        }
        rule.push_back({z,2/((1-z*z)*dp*dp)});
    }
    return rule;
}
struct Integral {
    double print=0,lamp=0,masked=0,atSurface=0,atAngle=0,mass=0;
    V target(bool m)const{return radiance(print,m?masked:lamp);}
};
long long evaluations=0;
// Unit disk x=sin(theta), y=t*cos(theta); split at surface AND
// angular mask boundaries to check both the true and proxy integrals.
Integral oracle(P p,double f,const Profile& g,const vector<Node>& rule,double radius=R){
    vector<double> stops{-kPi/2,kPi/2};
    for(double k:{1-f,-f})if(k&&abs(edge-p.x)<abs(k)*radius)
        stops.push_back(asin((edge-p.x)/(radius*k)));
    sort(stops.begin(),stops.end());
    Integral o;
    double sum=0;
    for(size_t j=1;j<stops.size();j++)for(auto u:rule){
        double h=(stops[j]-stops[j-1])/2,theta=stops[j-1]+(1+u.x)*h;
        double x=sin(theta),c=cos(theta);
        for(auto v:rule){
            double w=h*u.w*v.w*c*c/kPi;
            P a={radius*x,radius*c*v.x},s=p+a*(1-f),q=p+a*(-f);
            double b=g(q),r=g(s),m=s.x>=edge;
            o.print+=w*r;o.lamp+=w*b;o.masked+=w*m*b;
            o.atSurface+=w*m*r;o.atAngle+=w*(q.x>=edge)*b;
            o.mass+=w*m;sum+=w;evaluations+=2;
        }
    }
    assert(abs(sum-1)<1e-11);
    double z=f==1||!radius?(p.x>=edge?-1:1):clamp((edge-p.x)/(radius*(1-f)),-1.,1.);
    assert(abs(o.mass-(acos(z)-z*sqrt(1-z*z))/kPi)<1e-11);
    return o;
}
void controls(){
    auto rule=legendre(64);
    for(double focal:{500.,K}){
        Profile g(.06,focal);
        double radius=focal==500?2:R;
        double pin=0,inFocus=0,farFocus=0,midMask=0;
        for(int x=-32;x<=32;x++){
            P p{double(x),0};
            for(double f:{0.,.5,1.}){
                auto z=oracle(p,f,g,rule,0);
                pin=max({pin,abs(z.print-g(p)),abs(z.lamp-g(p)),abs(z.masked-(x>=edge)*g(p))});
                auto o=oracle(p,f,g,rule,radius);
                if(f==1)inFocus=max(inFocus,abs(o.print-g(p)));
                if(f==0)farFocus=max(farFocus,abs(o.lamp-g(p)));
                if(f==.5)midMask=max(midMask,peak(film(o.target(true))-film(radiance(o.print,o.atAngle))));
            }
        }
        cout<<"control focal "<<focal<<" radius "<<radius<<" pinLinear "<<pin
            <<" planeLinear "<<inFocus<<" angularLinear "<<farFocus<<" F2maskCodes "<<midMask<<endl;
        assert(max({pin,inFocus,farFocus})<1e-9);
    }
    evaluations=0;
}
double radial(double d,const Profile& g){
    constexpr int n=65536;
    double y=0;
    for(int i=0;i<n;i++)y+=g({d*sqrt((i+.5)/n),0});
    return y/n;
}

// One lattice with extra fields for the matched-budget comparisons.
// x: print AND unmasked lamp, y: coating, z: masked pinhole lamp.
// Quantize inputs to float, interpolate and integrate in double.
struct Atlas {
    struct Texel {float g,m,mg;};
    Texel table[2*W+1][2*W+1];
    explicit Atlas(const Profile& g){
        for(int y=-W;y<=W;y++)for(int x=-W;x<=W;x++){
            float a=g({double(x),double(y)}),m=x>=edge;
            table[W+y][W+x]={a,m,m*a};
        }
    }
    V read(P p)const{
        int x=floor(p.x),y=floor(p.y);
        assert(x>=-W&&x<W&&y>=-W&&y<W);
        V r{};
        for(int j=0;j<=1;j++)for(int i=0;i<=1;i++){
            auto t=table[W+y+j][W+x+i];
            r=r+V{t.g,t.m,t.mg}*((i?p.x-x:1-(p.x-x))*(j?p.y-y:1-(p.y-y)));
        }
        return r;
    }
};
vector<P> disk(int n){
    vector<P> d;
    for(int j=0;j<n;j++){
        double a=kPi*(3-sqrt(5.))*j,r=R*sqrt((j+.5)/n);
        d.push_back({r*cos(a),r*sin(a)});
    }
    return d;
}
struct Error {
    double code=0,lin=0,high=0,delta=0;
    V prev{};
    long n=0,bad=0,nt=0;
    void add(V target,V estimate,int t){
        V truth=film(target),out=film(estimate),e=out-truth;
        code+=dot2(e);high=max(high,peak(e));lin+=dot2(target-estimate);
        bad+=peak(bytes(truth)-bytes(out))>1;++n;
        if(t){delta+=dot2(e-prev);++nt;}
        prev=e;
    }
    void report(const char* name)const{
        cout<<name<<" n "<<n<<" scene "<<sqrt(lin/(3*n))<<" rms "<<sqrt(code/(3*n))
            <<" peak "<<high<<" gt1 "<<bad<<" delta "<<sqrt(delta/(3*nt))<<endl;
    }
};
struct Score {
    Error surface,far,best,idealSplit,idealProduct,split,product,joint,fresh;
    void report(bool m)const{
        cout<<"mask "<<m<<endl;
        surface.report("surface64");far.report("far64");best.report("bestOf9");
        idealSplit.report("idealSplit");split.report("split32");
        if(m){idealProduct.report("idealProduct");product.report("product32");}
        joint.report("joint32");fresh.report("fresh32");
    }
};
void measure(){
    Profile g(.06);
    rayCheck(g);
    Atlas atlas(g);
    auto d=disk(32),many=disk(64);
    auto low=legendre(48),high=legendre(96);
    Score scores[2];
    double refine=0,check=0,pair=0,floorLin=0,maskError=0,productError=0;
    long touched=0;
    for(int y=-16;y<=16;y+=4)for(int x=-32;x<=32;x+=2){
        P p={double(x),double(y)};
        // Same pinhole field at all focal settings, cache the nine
        // possible single disk sizes for the clairvoyant comparator.
        V disks[9]{};
        for(int i=0;i<=8;i++){
            for(P a:many)disks[i]=disks[i]+atlas.read(p+a*(i/8.));
            disks[i]=disks[i]/64;
        }
        for(int t=0;t<=8;t++){
            double f=t/8.;
            auto o=oracle(p,f,g,high),l=oracle(p,f,g,low);
            for(bool m:{false,true})refine=max(refine,peak(film(o.target(m))-film(l.target(m))));
            refine=max({refine,peak(film(radiance(o.print,o.atAngle))-film(radiance(l.print,l.atAngle))),
                        peak(film(radiance(o.print,o.atSurface))-film(radiance(l.print,l.atSurface)))});
            if(!x&&!y){
                check=max({check,abs(o.print-radial((1-f)*R,g)),abs(o.lamp-radial(f*R,g))});
                cout<<"centre f "<<f<<" mark "<<o.print<<" gloss "<<o.lamp
                    <<" masked "<<o.masked<<" product "<<o.mass*o.lamp
                    <<" split "<<o.atAngle<<endl;
            }
            // Identical RGB and Z for either assignment of red/blue to
            // the print and lamp under an aperture of zero.
            V a=film(o.target(false)),b=film(radiance(o.lamp,o.print));
            pair=max(pair,.5*peak(a-b));
            floorLin=max(floorLin,.5*abs(o.print-o.lamp));
            if(!t||t==8)assert(abs(o.masked-o.mass*o.lamp)<1e-10);
            if(t==4)assert(abs(o.print-o.lamp)<1e-9);
            if(x<edge&&o.masked>0)++touched;
            if(t==4){
                maskError=max(maskError,peak(film(o.target(true))-film(radiance(o.print,o.atAngle))));
                productError=max(productError,peak(film(o.target(true))-film(radiance(o.print,o.mass*o.lamp))));
            }

            V u{},v{};
            double paired=0,sr=0,sb=0,sm=0;
            for(P h:d){
                P s=p+h*(1-f),q=p+h*(-f);
                V tex=atlas.read(s),ang=atlas.read(q);
                u=u+tex/32;v=v+ang/32;
                paired+=tex.y*ang.x/32;
                double freshLamp=g(q);
                sr+=g(s)/32;sb+=freshLamp/32;sm+=(s.x>=edge)*freshLamp/32;
            }
            for(bool m:{false,true}){
                V truth=o.target(m);
                Score& r=scores[m];
                auto single=[&](int i){V k=disks[i];return radiance(k.x,m?k.z:k.x);};
                r.surface.add(truth,single(8-t),t);r.far.add(truth,single(t),t);
                V pick=single(0);
                for(int i=1;i<=8;i++)if(dot2(film(single(i))-film(truth))<dot2(film(pick)-film(truth)))pick=single(i);
                r.best.add(truth,pick,t);
                r.idealSplit.add(truth,radiance(o.print,m?o.atAngle:o.lamp),t);
                r.split.add(truth,radiance(u.x,m?v.z:v.x),t);
                r.idealProduct.add(truth,radiance(o.print,m?o.mass*o.lamp:o.lamp),t);
                r.product.add(truth,radiance(u.x,m?u.y*v.x:v.x),t);
                r.joint.add(truth,radiance(u.x,m?paired:v.x),t);
                r.fresh.add(truth,radiance(sr,m?sm:sb),t);
            }
        }
    }
    cout<<"refineCodes "<<refine<<" radialLinear "<<check<<" oracleProfiles "<<evaluations
        <<" atlasBytes "<<sizeof atlas<<" pairHalfCodes "<<pair<<" sameKernelHalfScene "<<floorLin
        <<" centreFocusMask "<<maskError<<" centreFocusProduct "<<productError
        <<" uncoatedCentreSeesLamp "<<touched<<endl;
    for(bool m:{false,true})scores[m].report(m);
    assert(refine<.001&&check<1e-6);
    assert(pair>1&&maskError>1&&productError>1);
    assert(scores[0].split.code==scores[0].joint.code);
    assert(scores[0].surface.code>scores[0].joint.code&&scores[1].split.code>scores[1].joint.code);
}
int main(int argc,char** argv){
    if(argc!=2||string(argv[1])!="focus")return 2;
    cout<<setprecision(9);
    for(double r:{.06,.35}){
        Profile g(r);
        double l=radial(R,g),c=g({0,0});
        cout<<"focus1 rough "<<r<<" axis "<<c<<" farDisk "<<l
            <<" halfGapCodes "<<.5*peak(film(radiance(c,l))-film(radiance(l,c)))<<endl;
    }
    controls();
    measure();
}
