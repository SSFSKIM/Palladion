// Reconstruction only. No access to clipped reference triangles or values.
#pragma once
namespace bevel {
using namespace relight;
constexpr double slope=.16/edge;
struct Vertex2 {
    XY p;
    double k,q; // x tilt coefficient, positive perspective denominator
};
struct Chord {
    XY point;
    double density;
};
inline Vertex2 intersection(Vertex2 a,Vertex2 b,double k){
    // k is a ratio of affine forms, not affine in screen distance.
    double r=(k-a.k)*a.q,s=(b.k-k)*b.q;
    double t=r/(r+s);
    return {a.p+(b.p-a.p)*t,k,a.q+(b.q-a.q)*t};
}
inline Chord integrateY(Vertex2 a,Vertex2 b){
    double sum=a.q+b.q;
    double t=(a.q+2*b.q)/(3*sum);
    return {a.p+(b.p-a.p)*t,.5*sum*abs(b.p.y-a.p.y)};
}
void algebraControl(){
    Vertex2 a{{0,0},-1,1},b{{1,1},2,2};
    auto cut=intersection(a,b,0);
    check(abs(cut.p.x-.2)<1e-14&&abs(cut.q-1.2)<1e-14,"projective crossing");
    auto chord=integrateY(a,b);
    check(abs(chord.density-1.5)<1e-14&&abs(chord.point.y-5./9)<1e-14,
          "weighted section centroid");
}
enum Method { Centre, AreaMean, Pair, Fan, Strip, Count };
constexpr const char* method[Count]={"centre","centroid","pair","fan3","strip"};
struct Bill {
    long active=0,full=0,clips=0,vertices=0,triangles=0,spans=0,panels=0;
    long edgeTests=0,empty=0,floorLights=0,reference=0,litSites=0;
    array<long,Count> lights{};
    double clipGap=0,areaGap=0,tiltGap=0;
    int maxNodes=0;
    void print()const{
        cout<<"active="<<active<<" full="<<full<<" clips="<<clips
            <<" vertices="<<vertices<<" fanTriangles="<<triangles
            <<" spans="<<spans<<" panels="<<panels<<" maxNodes="<<maxNodes
            <<" edgeTests="<<edgeTests<<" empty="<<empty<<" floorLights="<<floorLights
            <<" referenceTopHighLow="<<reference<<" litSites="<<litSites
            <<" clipGap="<<clipGap<<" areaGap="<<areaGap<<" tiltGap="<<tiltGap<<"\n";
    }
};
struct Patch {
    const Camera& c;
    const Surface& s;
    Pixel site;
    int j;
    Bill& bill;
    Ring poly{};
    V ray(XY p)const{return c.ray(site.first+p.x,site.second+p.y);}
    Vertex2 coord(XY p)const{
        V d=ray(p);
        double q=-d.z;
        check(q>0,"plane horizon");
        return {p,slope*(c.eye.x+(c.eye.z-height)*d.x/q),q};
    }
    V light(XY p,Method arm)const{
        ++bill.lights[arm];
        return s.value(c,ray(p),j);
    }
    void polygon(const axis::detail::Face& corners,double area){
        ++bill.active;
        if(area>=1.-1e-12){
            ++bill.full;
            for(XY p:{XY{0,0},XY{1,0},XY{1,1},XY{0,1}})poly.push(p);
        }else{
            ++bill.clips;
            for(auto p:corners)poly.push({p.x-site.first,p.y-site.second});
            Ring b{};
            b.cut(poly,[](XY p){return p.x;});
            poly.cut(b,[](XY p){return 1-p.x;});
            b.cut(poly,[](XY p){return p.y;});
            poly.cut(b,[](XY p){return 1-p.y;});
        }
        check(poly.count>=3,"missing positive top");
        bill.vertices+=poly.count;
    }
    // Exact area, first and second screen moments from the three-point
    // rule. Only the fan control evaluates lighting at these three sites.
    void controls(double expected,array<V,Count>& value)const{
        double area=0,xx=0,xy=0,yy=0;
        XY moment{};
        V total{};
        for(int i=1;i+1<poly.count;i++){
            XY a=poly.p[0],b=poly.p[i],d=poly.p[i+1],e=b-a,f=d-a;
            double mass=.5*abs(e.x*f.y-e.y*f.x);
            if(!mass)continue;
            ++bill.triangles;
            area+=mass;
            XY center=(a+b+d)*(1./3);
            moment=moment+center*mass;
            for(auto p:{a,b,d}){
                XY z=(p+center)*.5;
                double w=mass/3;
                xx+=z.x*z.x*w;xy+=z.x*z.y*w;yy+=z.y*z.y*w;
                total=total+light(z,Fan)*w;
            }
        }
        bill.clipGap=max(bill.clipGap,abs(area-expected));
        check(area>0&&abs(area-expected)<1e-8,"top polygon mismatch");
        XY mu=moment*(1/area);
        value[AreaMean]=light(mu,AreaMean);
        value[Fan]=total/area;
        xx=xx/area-mu.x*mu.x;xy=xy/area-mu.x*mu.y;yy=yy/area-mu.y*mu.y;
        // Covariance times local tilt gradient, divided by its RMS.
        // The overall scale of the gradient cancels.
        V d=ray(mu);
        double gx=c.right.x-c.right.z*d.x/d.z,gy=-c.up.x+c.up.z*d.x/d.z;
        XY v{xx*gx+xy*gy,xy*gx+yy*gy};
        double variance=gx*v.x+gy*v.y;
        XY shift=variance>1e-16?v*(1/sqrt(variance)):XY{};
        value[Pair]=(light(mu-shift,Pair)+light(mu+shift,Pair))*.5;
    }
    V strips(double expected)const{
        Vertex2 v[12]{};
        double knots[12]{};
        for(int i=0;i<poly.count;i++){
            v[i]=coord(poly.p[i]);
            int pos=i;
            while(pos&&knots[pos-1]>v[i].k){
                knots[pos]=knots[pos-1];--pos;
            }
            knots[pos]=v[i].k;
        }
        const double jac=c.focal/(slope*(c.eye.z-height)*abs(c.right.x));
        const double alpha=max(.002,sq(s.m.rough));
        constexpr double offset=.5*.774596669241483377;
        constexpr double nodes[]={.5-offset,.5,.5+offset},weights[]={5./18,8./18,5./18};
        double area=0;
        V sum{};
        int count=0;
        for(int i=1;i<poly.count;i++){
            double lo=knots[i-1],hi=knots[i];
            if(hi-lo<1e-13)continue;
            int index[2]{},edges=0;
            double mid=(lo+hi)*.5;
            // A convex polygon has exactly two spanning edges on this
            // open interval. Identify them once, not for each light.
            for(int k=0;k<poly.count;k++){
                ++bill.edgeTests;
                double a=v[k].k,b=v[(k+1)%poly.count].k;
                if(min(a,b)<mid&&mid<max(a,b)){
                    check(edges<2,"nonconvex section");index[edges++]=k;
                }
            }
            check(edges==2,"missing section edge");
            ++bill.spans;
            int panels=max(1,int(ceil((hi-lo)/alpha)));
            bill.panels+=panels;
            double step=(hi-lo)/panels;
            for(int l=0;l<panels;l++)for(int m=0;m<3;m++){
                double k=lo+step*(l+nodes[m]);
                auto point=[&](int id){
                    return intersection(v[id],v[(id+1)%poly.count],k);
                };
                auto a=point(index[0]),b=point(index[1]);
                Chord chord=integrateY(a,b);
                // Evaluation-only identity checks, not a lighting decision.
                for(auto p:{a.p,b.p,chord.point})
                    bill.tiltGap=max(bill.tiltGap,abs(coord(p).k-k));
                double w=step*weights[m]*jac*chord.density;
                area+=w;
                sum=sum+light(chord.point,Strip)*w;
                ++count;
            }
        }
        bill.areaGap=max(bill.areaGap,abs(area-expected));
        bill.maxNodes=max(bill.maxNodes,count);
        check(area>0&&abs(area-expected)<1e-7,"section area mismatch");
        return sum/area;
    }
};
} // namespace bevel
