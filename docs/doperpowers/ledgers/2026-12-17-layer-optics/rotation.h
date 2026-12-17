// Test the hypothesis that *edge positions*, not emitted radiance,
// remain interpolable over a camera turn. No frozen primary direction.
namespace turn {
struct Input {
    const Stack& scene;
    Ray ray;
    int site;
    double angular;
    Input(const Stack& s,int i,double rate):scene(s),ray(s.time,i),site(i),angular(rate){}
    double slope(double t) const{return .006+.004*sin(.33*scene.time)+.004*t;}
    Ray at(double t) const {
        auto d=ray.d;
        double a=t*angular,c=cos(a),b=sin(a);
        V rotated{d.x*c+d.z*b,d.y,d.z*c-d.x*b};
        V camera=ray.start-d*(.16/d.z)+V{travel*t,0,0};
        Ray r=ray;r.d=rotated;r.start=camera+rotated*(.16/rotated.z);
        return r;
    }
};
struct Poly {
    double a,b,c;
    Poly(double l,double m,double h,bool linear):a(linear?0:(l+h)*.5-m),
        b((h-l)*.5),c(linear?(l+h)*.5:m){}
    double at(double x)const{return (a*x+b)*x+c;}
    double area(double x,double y)const{
        return (y-x)*(c+b*(x+y)*.5+a*(x*x+x*y+y*y)/3);
    }
};
struct Split {
    array<double,12> times;
    int n=2;
    Split(double l,double h){times[0]=l;times[1]=h;}
    void add(double t){if(t>times[0]&&t<times[1]){assert(n<12);times[n++]=t;}}
    void add(Poly p) {
        if(p.a==0){if(p.b!=0)add(-p.c/p.b);return;}
        double d=sq(p.b)-4*p.a*p.c;
        if(d<=0)return;
        double q=-.5*(p.b+copysign(sqrt(d),p.b));
        add(q/p.a);if(q!=0)add(p.c/q);
    }
    void sort(){for(int i=1;i<n;i++)for(int j=i;j>0&&times[j]<times[j-1];j--)swap(times[j],times[j-1]);}
};
#include "disk.h"
struct Sample {V p,d;double w;};
using Bundle=array<Sample,3>;
struct Work {
    long beams=0,points=0,roots=0,events=0,leaves=0,cut=0;
    int peak=0;
};
struct Sweep {
    const Input& in;
    bool linear;
    double cutoff;
    double mid=0,scale=0;
    Work work;
    bool quartic=false;
    DiskWork disk;
    array<double,N> z{};
    bool valid=true;
    Sweep(const Input& r,bool line,double bound):in(r),linear(line),cutoff(bound) {
        for(int i=1;i<N;i++)z[i]=z[i-1]+in.scene.mm[i-1]*unitLength;
    }
    double time(int j)const{return mid+scale*(j-1);}
    template<class Fn> Poly poly(Fn f)const{
        return {f(0),linear?0.:f(1),f(2),linear};
    }
    V integrate(const Bundle& rays,int i,double lo,double hi,int depth) {
        ++work.beams;work.peak=max(work.peak,depth);
        if(max({rays[0].w,rays[1].w,rays[2].w})<cutoff){++work.cut;return {};}
        if(depth>64){valid=false;return {};}
        // All knots refer to the same path, even if at some knot a
        // previous marking or the wall would have hidden it.
        Bundle pass{},bounce{};
        int sign=rays[0].d.z>0?1:-1;
        const auto& s=in.scene;
        bool exit=i<0||i>=N;
        for(int j=0;j<3;j+=linear?2:1) {
            ++work.points;
            const auto& r=rays[j];
            double k=i==2||i==3?in.slope(time(j)):0;
            double base=i<0?-ds:i>=N?z.back()+ds:z[i];
            double dist=(base+k*(r.p.x-.34)-r.p.z)/(r.d.z-k*r.d.x);
            if(r.d.z*sign<=0||r.d.x<=0||!isfinite(dist)){valid=false;return {};}
            V q=r.p+r.d*dist;
            if(exit){pass[j]={q,r.d,r.w};continue;}
            V n=unit({k*sign,0,-double(sign)});
            double c=-dot(r.d,n);
            bool inside=sign>0?(i%2==1):(i%2==0);
            double eta=inside?indexOfGlass:1/indexOfGlass;
            double h=1-eta*eta*(1-c*c);
            if(c<=0||h<=0){valid=false;return {};}
            double b=sqrt(h);
            double R=.5*(sq((c-eta*b)/(c+eta*b))+sq((eta*c-b)/(eta*c+b)));
            pass[j]={q,unit(r.d*eta+n*(eta*c-b)),r.w*(1-R)};
            bounce[j]={q,unit(r.d+n*(2*c)),r.w*R};
        }
        auto x=poly([&](int j){return pass[j].p.x;});
        auto y=poly([&](int j){return pass[j].p.y;});
        auto power=poly([&](int j){return rays[j].w;});
        Split split(lo,hi);
        auto root=[&](auto f){++work.roots;split.add(poly(f));};
        auto strip=[&](auto f,double radius){
            for(int side:{-1,1})root([&](int j){return f(j)+side*radius;});
        };
        auto circle=[&](double a,double b,double r){
            if(quartic){circles(split,x,y,a,b,r,disk);return;}
            root([&](int j){return sq(pass[j].p.x-a)+sq(pass[j].p.y-b)-r*r;});
        };
        root([&](int j){return pass[j].p.x-wall;});
        if(i<0)strip([&](int j){return pass[j].p.x-.495-.107*sin(.36*s.time)
            -.34*pass[j].p.y+.055*time(j);},s.thin?.0008:.019);
        else if(i>=N){
            strip([&](int j){return pass[j].p.x-.43-.14*cos(.34*s.time);},.029);
            circle(.60,.027,.038);
        }else if(i==2){
            strip([&](int j){return pass[j].p.x-.263-.113*sin(.34*s.time)-(s.edit==2?.053:0)+
                .27*pass[j].p.y-.041*time(j);},.014);
            strip([&](int j){return pass[j].p.y;},.060);
        }else if(i==4)circle(.46-.062*cos(.48*s.time),.005,.041);
        work.events+=split.n-2;
        split.sort();
        V sum{};
        for(int j=1;j<split.n;j++){
            double a=split.times[j-1],b=split.times[j];
            if(a==b)continue;
            double u=.5*(a+b);
            V p{x.at(u),y.at(u),0};
            if(p.x>=wall)continue;
            auto current=s;current.shutter=mid+scale*u;
            if(exit||current.decal(i,p)){
                ++work.leaves;
                V value=exit?current.exitLight(i>=N,p):current.surface(i);
                sum=sum+value*(power.area(a,b)*scale);
            }else{
                V t=integrate(pass,i+sign,a,b,depth+1);
                V r=integrate(bounce,i-sign,a,b,depth+1);
                sum=sum+t+r;
            }
        }
        return sum;
    }
    V sweep(int pieces) {
        V total;
        for(int p=0;p<pieces;p++){
            scale=.5/pieces;mid=(p+.5)/pieces-.5;
            Bundle rays{};
            for(int j=0;j<3;j+=linear?2:1){
                Ray r=in.at(time(j));
                rays[j]={r.start,r.d,1};
            }
            total=total+integrate(rays,0,-1,1,0);
        }
        assert(valid&&isfinite(length2(total)));
        return total;
    }
};
struct Result {
    Stats score;
    long rays=0,roots=0,events=0,leaves=0;
    void add(const Sweep& s,V estimate,V truth,int f,int i) {
        Counters c;c.nodes=s.work.beams;
        rays+=s.work.points;roots+=s.work.roots;events+=s.work.events;leaves+=s.work.leaves;
        score.add(estimate,truth,c,f,i);
    }
    void print(string label)const{
        score.print(label);cout<<" knotVisits "<<rays<<" roots "<<roots<<" events "<<events
            <<" shaded "<<leaves<<"\n";
    }
};
V direct(const Input& in,int n,Counters& w){
    V sum;
    for(int j=0;j<n;j++){
        double t=(j+.5)/n-.5;
        auto s=in.scene;s.shutter=t;
        Tilt g(s,in.slope(t));g.cut=1e-7;
        Ray r=in.at(t);
        sum=sum+g.run(0,r.start,r.d);
        w.nodes+=g.total;
    }
    return sum/n;
}
int test() {
    for(double angle:{.035,.15}) {
        array<Result,6> report;
        Stats independent,coarse,higher;
        long full=0;
        for(int f=0;f<F;f++)for(int i:{1,7,12}){
            Stack stack(f,2,2);stack.thin=true;
            Input input(stack,i,angle);
            Sweep ref(input,false,0);
            V truth=ref.sweep(16);
            full+=ref.work.points;
            int k=0;
            for(auto [line,pieces,cut]:{tuple{true,1,1e-7},tuple{false,1,1e-7},
                    tuple{false,2,1e-7},tuple{false,4,1e-7},tuple{false,8,1e-7},tuple{false,8,0.}}) {
                Sweep arm(input,line,cut);
                auto val=arm.sweep(pieces);
                report[k++].add(arm,val,truth,f,i);
            }
            Counters small,mid,high;
            auto x=direct(input,8,small),y=direct(input,64,mid);
            coarse.add(x,truth,small,f,i);higher.add(y,truth,mid,f,i);
            if(i==7){
                V point=direct(input,8191,high);
                independent.add(point,truth,high,f,i);
            }
        }
        cout<<"yawSpan "<<angle<<" referenceKnotVisits "<<full<<"\n";
        cout<<"method linearRMS codeRMS peak adjacent wrong pathCalls maxCalls\n";
        int j=0;
        for(string label:{"line","quad","quad2","quad4","quad8","full8"})report[j++].print(label);
        coarse.print("point8");higher.print("point64");independent.print("point8191site7");
        cout<<flush;
    }
    return 0;
}
#include "compare.h"
} // namespace turn
