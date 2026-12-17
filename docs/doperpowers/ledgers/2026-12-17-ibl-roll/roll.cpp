// A lighting ambiguity, not a change to the current W3d environment.
// Rotate an HDR environment about a fixed ideal reflection direction R.
#include "../2026-12-17-shot-ggx/film.h"
#include <complex>
using C=complex<double>;
constexpr double tau=2*kPi;
constexpr V axis{0,0,1};
struct Site {
    V n,v;
    double nv;
    Material m{{.1,.7,.6},{0,0,0},.5,double(.35f)};
    explicit Site(double z):n{sqrt(1-z*z),0,z},v(n*(2*z)-axis),nv(z){
        assert(peak(n*(2*dot(n,v))-v-axis)<1e-12);
    }
    double response(V l)const{return shade(m,n,v,l).spec.x/E.x;}
    // Independent scalar evaluation for direct checks.
    double scalar(double x,double z)const{
        double nl=n.x*x+n.z*z;
        if(nl<=0)return 0;
        double vh=sqrt(.5*(1+v.x*x+v.z*z));
        double nh=min(1.,(nv+nl)/(2*vh));
        double a4=sq(sq(m.rough));
        double D=a4/(kPi*sq((1-nh*nh)+a4*nh*nh));
        double Vg=.5/(nl*hypot(nv*sqrt(1-a4),sqrt(a4))+nv*hypot(nl*sqrt(1-a4),sqrt(a4)));
        return nl*D*Vg*(.04+.96*pow(1-vh,5));
    }
    V code(double spec)const{
        // Equal-energy white panorama. Other light is fixed, including diffuse.
        return Film{V{.08,.09,.11}+V{1,1,1}*(m.opacity*spec),1}.code();
    }
};
// Smooth analytic lat-long map. Arc widths below are radians of longitude,
// not solid angles. Offset the narrowest source by a non-grid phase.
struct Patch {double theta,radial,phi,width,light;};
constexpr Patch room[]={{.143,.014,.417,.032,490.},{.31,.06,2.13,.18,7.},{.9,.32,4.1,.55,.9}};
constexpr Patch strip[]={{.23,.007,2.71,.008,3500.},{.072,.012,.81,.17,96.},{.53,.19,5.26,.09,6.}};
double radial(Patch p,double theta){return p.light*exp(-.5*sq((theta-p.theta)/p.radial));}
double ring(Patch p,double phi){return exp((cos(phi-p.phi)-1)/sq(p.width));}
void fft(vector<C>& a){
    int n=a.size();
    assert(n>1&&(n&(n-1))==0);
    for(int i=1,j=0;i<n;i++){
        int b=n>>1;
        for(;b&j;b>>=1)j^=b;
        j^=b;if(i<j)swap(a[i],a[j]);
    }
    for(int len=2;len<=n;len*=2){
        C phase=polar(1.,-tau/len);
        for(int off=0;off<n;off+=len){
            C w=1;
            for(int j=off;j<off+len/2;j++){
                C u=a[j],v=a[j+len/2]*w;
                a[j]=u+v;a[j+len/2]=u-v;w*=phase;
            }
        }
    }
}
struct Band {
    // Discrete integral over polar rings, then circular correlation.
    // For an environment rolled by angle p, use L(theta,phi-p).
    vector<C> modes;
    Band(Site site,const Patch* map,int rows,int n):modes(n/2+1){
        vector<C> k(n),light(n);
        vector<V> xy(n);
        vector<array<double,3>> lobes(n);
        for(int j=0;j<n;j++){
            double phi=tau*(j+.5)/n;
            xy[j]={cos(phi),sin(phi),0};
            for(int i=0;i<3;i++)lobes[j][i]=ring(map[i],phi);
        }
        for(int row=0;row<rows;row++){
            double u=(row+.5)/rows,theta=kPi*u*u,r=sin(theta),z=cos(theta);
            double weight=tau*r*(tau*u/rows)/(double(n)*n);
            array<double,3> amplitude;
            for(int i=0;i<3;i++)amplitude[i]=radial(map[i],theta);
            for(int j=0;j<n;j++){
                k[j]=site.response(xy[j]*r+axis*z);
                light[j]=.025+inner_product(amplitude.begin(),amplitude.end(),lobes[j].begin(),0.);
            }
            fft(k);fft(light);
            for(int j=0;j<=n/2;j++)modes[j]+=k[j]*conj(light[j])*weight;
        }
        for(int j=1;j<n/2;j++)modes[j]*=2;
    }
    double at(double p,double shutter,int keep=100000)const{
        // Real part of the positive frequency sum; shutter centred at p.
        int limit=min(int(modes.size())-1,keep);
        C phase=polar(1.,p),q=1;
        double y=real(modes[0]);
        for(int i=1;i<=limit;i++){
            q*=phase;
            double a=.5*i*shutter;
            y+=real(modes[i]*q)*(a?sin(a)/a:1.);
        }
        return y;
    }
    double tail(int keep,double shutter)const{
        double bound=0;
        for(int i=keep+1;i<int(modes.size());i++){
            double a=.5*i*shutter;
            bound+=abs(modes[i])*(a?abs(sin(a)/a):1.);
        }
        return bound;
    }
};
// Equal scalar budget to M complex terms plus the mean. Cumulative energy
// and ordinate per knot, cyclic Hermite; four reads at each endpoint.
struct Prefix {
    vector<double> areas,heights;
    double total,h;
    explicit Prefix(const Band& b,int n):areas(n),heights(n),total(real(b.modes[0])*tau),h(tau/n){
        for(int i=0;i<n;i++){
            heights[i]=b.at(i*h,0);
            double x=i*h;
            areas[i]=x*b.at(x*.5,x);
        }
    }
    double at(double p,bool derivative)const{
        double cycles=floor(p/tau);
        double f=(p-cycles*tau)/h;
        int n=areas.size(),i=clamp(int(f),0,n-1),j=(i+1)%n;
        double t=f-i,b=j?areas[j]:total,a=areas[i];
        double d=heights[i]*h,e=heights[j]*h;
        double c2=3*(b-a)-2*d-e,c3=2*(a-b)+d+e;
        if(derivative)return (d+t*(2*c2+3*t*c3))/h;
        return cycles*total+a+t*(d+t*(c2+t*c3));
    }
    double mean(double p,double width)const{
        if(!width)return at(p,true);
        return (at(p+.5*width,false)-at(p-.5*width,false))/width;
    }
};
// Separate world-space scalar integration: linear theta (no polar warp),
// different phase offsets, direct source rotation, no Fourier table.
double direct(Site s,const Patch* map,double roll,int rows,int n){
    vector<double> x(n);
    vector<array<double,3>> l(n);
    for(int j=0;j<n;j++){
        double p=tau*(j+.5)/n;
        x[j]=cos(p);
        for(int k=0;k<3;k++)l[j][k]=ring(map[k],p-roll);
    }
    double sum=0;
    for(int i=0;i<rows;i++){
        double theta=kPi*(i+.5)/rows,z=cos(theta),r=sin(theta);
        array<double,3> a;
        for(int k=0;k<3;k++)a[k]=radial(map[k],theta);
        for(int j=0;j<n;j++)sum+=s.scalar(r*x[j],z)*r*(.025+inner_product(a.begin(),a.end(),l[j].begin(),0.));
    }
    return sum*kPi*tau/(double(n)*rows);
}
struct Error {
    double top=0,rms=0,delta=0;
    V prior{};
    int n=0,negative=0,packed=0;
    void add(Site s,double truth,double est){
        V a=s.code(truth),b=s.code(max(0.,est)),err=b-a;
        negative+=est<0;
        auto q=[](double x){return round(x);};
        packed+=peak(each(a,q)-each(b,q))>1;
        if(n)delta+=dot2(prior-err);
        prior=err;
        ++n;rms+=dot2(err);top=max(top,peak(err));
    }
    void print(string label)const{
        cout<<" "<<label<<" rms "<<sqrt(rms/(3*n))<<" peak "<<top<<" adjacent "<<sqrt(delta/(3*(n-1)))
            <<" negative "<<negative<<" packed>1 "<<packed<<"\n";
    }
};
void study(double nv,const Patch* map){
    Site s(nv);
    Band a(s,map,256,1024),b(s,map,512,2048);
    double check=0,wrong=0;
    for(double p:{.071,.417,1.824,4.12,5.013}){
        auto truth=s.code(direct(s,map,p,1024,2048));
        check=max(check,peak(truth-s.code(b.at(p,0))));
        wrong=max(wrong,peak(truth-s.code(b.at(-p,0))));
    }
    cout<<"nv "<<nv<<" map "<<(map==room?"room":"strip")<<" direct "<<check<<" reverse "<<wrong<<"\n";
    if(nv==1)assert(wrong<.01);
    if(nv==.12)assert(wrong>1);
    Prefix p16(a,16),p64(a,64);
    for(double width:{0.,.15,.65}){
        Error dc,f4,f16,f64,t16,t64,quad,left;
        double low=1e10,high=-1e10,integralCheck=0;
        for(int j=0;j<256;j++){
            double p=tau*(j+.317)/256,goal=b.at(p,width);
            low=min(low,s.code(goal).x);high=max(high,s.code(goal).x);
            quad.add(s,goal,a.at(p,width));
            dc.add(s,goal,a.at(p,width,0));
            f4.add(s,goal,a.at(p,width,4));f16.add(s,goal,a.at(p,width,16));f64.add(s,goal,a.at(p,width,64));
            t16.add(s,goal,p16.mean(p,width));t64.add(s,goal,p64.mean(p,width));
            if(width){
                double coarse=0;
                for(int k=0;k<8;k++)coarse+=b.at(p+width*(k/8.-.5),0)/8;
                left.add(s,goal,coarse);
                if(j%32==0){
                    double control=0;
                    for(int k=0;k<512;k++)control+=b.at(p+width*((k+.5)/512-.5),0)/512;
                    integralCheck=max(integralCheck,peak(s.code(control)-s.code(goal)));
                }
            }
        }
        cout<<"width "<<width<<" radialFloor "<<.5*(high-low)<<" rate "<<quad.top<<" time "<<integralCheck
            <<" linearTail16 "<<a.tail(16,width)<<" linearTail64 "<<a.tail(64,width)<<"\n";
        dc.print("DC");f4.print("m4");f16.print("m16");t16.print("p16");f64.print("m64");t64.print("p64");
        if(width)left.print("u8");
    }
}
#include "shared.h"
#include "split.h"
int main(int argc,char** argv){
    if(argc!=2)return 2;
    cout<<fixed<<setprecision(7);
    if(string(argv[1])=="shared"){shared();return 0;}
    if(string(argv[1])=="split"){split();return 0;}
    if(string(argv[1])!="roll")return 2;
    for(double z:{1.,.5,.12,.04})study(z,room);
    for(double z:{.12,.04})study(z,strip);
}
