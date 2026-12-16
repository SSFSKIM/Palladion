// A finite diffuse reflector: multiply the two transports at the same
// panel position. One cosine-power distance factor on each leg. Direct
// emission is not part of this measurement.
#include <bit>
#include "pilot.h"
namespace bounce {
constexpr int F=18,S=12;
constexpr double L=1.45, h=2.14, lambda=h/H;
struct Cost {long clips=0,projections=0,vertices=0,panels=0,shadows=0,density=0;};
struct Aperture {
    // A physical open interval along normal n in a thin black screen;
    // test scenes keep the two legs on opposite sides at its height.
    V n;
    double a,b;
    bool contains(V p,V q)const{
        double x=dot(n,p+(q-p)*lambda);
        return a<x&&x<b;
    }
};
struct State {
    V lamp,eye;
    Aperture key,fill;
    V color;
    double gain;
    State(int f,int i,int edit) {
        double t=f/(F-1.);
        lamp={-3.42+(edit==1?.54:0),-.25+.34*t,0};
        eye={2.82+.22*(i%4),-.41+.43*(i/4),0};
        double w=.12*2;
        double x=-2.33+.72*t;
        double a=.35+.4*t;
        key={{cos(a),sin(a),0},x,x+w};
        double b=1.22-.34*t;
        double y=1.12-.37*t+(edit==2?.12:0);
        fill={{cos(b),sin(b),0},y,y+.13};
        gain=edit==1?1.4:1;
        color=edit==3?V{.21,.71,.49}:V{.92,.34,.09};
        assert(lamp.x*(1-lambda)+lambda*L<0&&eye.x*(1-lambda)-lambda*L>0);
    }
    double kernel(V p,V q) const {
        double d=length2(q-p);
        return sq(H/d);
    }
    V evaluate(double transfer)const{
        // 60,000 cd key, diffuse albedo color on the reflector and .75
        // at the receiver, panel and receiver normals facing each other.
        return color*(transfer*60000*.75*gain/sq(numbers::pi));
    }
};
struct Polygon {
    array<V,10> v{{{-L,-L,H},{L,-L,H},{L,L,H},{-L,L,H}}};
    int n=4;
    void clip(V normal,double offset,Cost& cost) {
        if(!n)return;
        ++cost.clips;cost.vertices+=n;
        Polygon next;next.n=0;
        V a=v[n-1];double x=dot(a,normal)-offset;
        for(int i=0;i<n;i++){
            V b=v[i];double y=dot(b,normal)-offset;
            if((x>0)!=(y>0))next.v[next.n++]=a+(b-a)*(x/(x-y));
            if(y>0)next.v[next.n++]=b;
            a=b;x=y;
        }
        *this=next;
    }
    void cut(V p,Aperture s,Cost& cost) {
        ++cost.projections;
        double u=dot(s.n,p)*(1-lambda);
        clip(s.n,(s.a-u)/lambda,cost);
        clip(s.n*(-1),(u-s.b)/lambda,cost);
    }
    double area()const{
        double v0=0;
        for(int i=1;i+1<n;i++)v0+=cross(v[i]-v[0],v[i+1]-v[0]).z*.5;
        return v0;
    }
    double integrate(const State& s,Cost& cost,bool one)const{
        double sum=0;
        for(int i=1;i+1<n;i++) {
            V p=v[0],q=v[i],r=v[i+1];
            double a=cross(q-p,r-p).z*.5;
            if(a<=0)continue;
            ++cost.panels;
            auto add=[&](double x,double y,double w){
                V sample=p+(q-p)*x+(r-p)*y;
                ++cost.density;
                sum+=a*w*s.kernel(s.lamp,sample)*s.kernel(s.eye,sample);
            };
            if(one)add(1./3,1./3,1.);
            else {
                for(auto [x,w]:{pair{.445948490915965,.223381589678011},pair{.091576213509771,.109951743655322}}) {
                    add(x,x,w);add(1-2*x,x,w);add(x,1-2*x,w);
                }
            }
        }
        return sum;
    }
};
// No polygon projection in control: intersect physical half-space tests
// independently on a scan line. Axis swap changes both clipping and quadrature.
double reference(const State& s,int steps,bool other){
    double sum=0;
    for(int i=0;i<steps;i++){
        double d=L*(2*(i+.5)/steps-1);
        V a=other?V{-L,d,H}:V{d,-L,H},b=other?V{L,d,H}:V{d,L,H};
        double l=0,r=1;
        for(auto [p,g]:{pair{s.lamp,s.key},pair{s.eye,s.fill}}) {
            double x=dot(g.n,p+(a-p)*(h/H)),y=dot(g.n,p+(b-p)*(h/H));
            if(x==y){if(x<g.a||x>g.b)r=l;continue;}
            double u=(g.a-x)/(y-x),v=(g.b-x)/(y-x);
            l=max(l,min(u,v));r=min(r,max(u,v));
        }
        if(l>=r)continue;
        double w=(r-l)*.5;
        for(auto [node,wt]:{pair{.1834346424956498,.362683783378362},pair{.525532409916329,.3137066458778873},
                            pair{.7966664774136267,.2223810344533745},pair{.9602898564975363,.1012285362903763}})
            for(int sign:{-1,1}) {
                V q=a+(b-a)*(l+w*(1+sign*node));
                double a2=dot(s.lamp-q,s.lamp-q),b2=dot(s.eye-q,s.eye-q);
                sum+=w*wt*sq(H*H/(a2*b2));
            }
    }
    return sum*sq(2*L)/steps;
}
} // namespace bounce

namespace bounce {
// Importance sample the smaller projected aperture, using fan-area prefix
// inversion. Test the other segment independently. Full intersection arm
// uses the same mapping but no residual visibility query.
double point(const State& s,const Polygon& key,const Polygon& fill,int n,unsigned seed,
             Cost& w,bool joint){
    const auto& p=joint||key.area()<fill.area()?key:fill;
    bool source=&p==&key;
    if(p.n<3)return 0;
    double cdf[10]{};
    for(int i=1;i+1<p.n;i++){
        cdf[i]=cdf[i-1]+max(0.,cross(p.v[i]-p.v[0],p.v[i+1]-p.v[0]).z*.5);
        ++w.panels;
    }
    double area=cdf[p.n-2];
    if(area<=0)return 0;
    double sum=0;
    for(int i=0;i<n;i++){
        double u=scramble(i,n,mix(seed))*area,v=scramble(reverseBits(i,n),n,mix(seed+1));
        int j=1;while(j+2<p.n&&cdf[j]<=u)++j;
        double a=sqrt((u-cdf[j-1])/(cdf[j]-cdf[j-1]));
        V q=p.v[0]*(1-a)+(p.v[j]*(1-v)+p.v[j+1]*v)*a;
        if(!joint) {
            ++w.shadows;
            if(source?!s.fill.contains(s.eye,q):!s.key.contains(s.lamp,q))continue;
        }
        ++w.density;
        sum+=s.kernel(s.lamp,q)*s.kernel(s.eye,q);
    }
    return sum*area/n;
}
constexpr int reps=16;
V display(V rgb){return each(Film{rgb,1}.code(),[](double x){return floor(x+.5);});}
struct Score {
    V prev[S][reps]{};
    double linear=0,code=0,adjacent=0,peak=0;
    int count=0,adj=0,falseDark=0,spill=0;
    void add(V val,V ref,int f,int i,int r=0){
        V e=display(val)-display(ref);
        assert(isfinite(length2(val)));
        linear+=length2(val-ref)/3;code+=length2(e)/3;
        peak=max(peak,sqrt(length2(e)/3));++count;
        falseDark+=length2(display(val))==0&&length2(display(ref))>0;
        spill+=length2(display(val))>0&&length2(display(ref))==0;
        if(f){adjacent+=length2(e-prev[i][r])/3;++adj;}
        prev[i][r]=e;
    }
    void print(string name,Cost w,int times){
        cout<<name<<" "<<sqrt(linear/count)<<" "<<sqrt(code/count)<<" "<<peak<<" "<<sqrt(adjacent/adj)
            <<" "<<falseDark<<"/"<<count<<" "<<spill<<"/"<<count<<" "<<w.panels/double(times)
            <<" "<<w.shadows/double(times)<<" "<<w.density/double(times)<<"\n";
    }
};
bool identical(V a,V b){return bit_cast<array<uint64_t,3>>(a)==bit_cast<array<uint64_t,3>>(b);}
struct Entry {Polygon source;double transfer[S]{};};
int run(bool stale) {
    Entry saved[F];
    for(int edit:{0,1,2,3}){
        array<Score,6> score;
        array<Cost,6> cost;
        Cost build,publish,audit;
        int dark=0,dis=0,verified=0,mismatch=0;
        bool prior[S]{};
        double maxArea=0;
        for(int f=0;f<F;f++){
            State shared(f,0,edit);
            Polygon key;
            if(edit==0||edit==1)key.cut(shared.lamp,shared.key,build);
            else key=saved[f].source;
            if(edit==0)saved[f].source=key;
            for(int i=0;i<S;i++){
                State s(f,i,edit);
                Polygon fill;
                fill.cut(s.eye,s.fill,publish);
                Polygon joint=key;
                joint.cut(s.eye,s.fill,edit==3?audit:build);
                double transfer=edit==3?saved[f].transfer[i]:joint.integrate(s,cost[1],false);
                if(edit==0)saved[f].transfer[i]=transfer;
                if(stale)transfer=saved[f].transfer[i];
                Polygon fresh;
                fresh.cut(s.lamp,s.key,audit);
                fresh.cut(s.eye,s.fill,audit);
                double rebuilt=fresh.integrate(s,audit,false);
                auto actual=s.evaluate(transfer);
                auto direct=s.evaluate(rebuilt);
                if(!identical(actual,direct)||!identical(display(actual),display(direct))){
                    if(stale){
                        cerr<<"FAIL stale transfer edit="<<edit<<" frame="<<f<<" site="<<i<<" codeDelta "
                            <<sqrt(length2(display(actual)-display(direct))/3)<<"\n";
                        return 1;
                    }
                    throw runtime_error("cache hit differs from fresh");
                }
                ++verified;
                mismatch+=!identical(display(direct),display(s.evaluate(saved[f].transfer[i])));
                double area=joint.area();
                maxArea=max(maxArea,area);
                bool visible=area>1e-12;
                dark+=!visible;dis+=f&&visible&&!prior[i];prior[i]=visible;
                V ref=s.evaluate(reference(s,8192,false));
                score[0].add(s.evaluate(reference(s,4096,true)),ref,f,i);
                score[1].add(actual,ref,f,i);
                score[2].add(s.evaluate(joint.integrate(s,cost[2],true)),ref,f,i);
                // Give the smeared arm very good smooth shading (same
                // six-point triangle rule), but decorrelate the two masks.
                Polygon full;
                double mass=key.area()*fill.area()/sq(4*L*L);
                score[3].add(s.evaluate(full.integrate(s,cost[3],false)*mass),ref,f,i);
                for(int r=0;r<reps;r++){
                    unsigned seed=2*(i*reps+r);
                    score[4].add(s.evaluate(point(s,key,fill,64,seed,cost[4],false)),ref,f,i,r);
                    score[5].add(s.evaluate(point(s,joint,fill,16,seed,cost[5],true)),ref,f,i,r);
                }
            }
        }
        cout<<"edit "<<edit<<" dark "<<dark<<" reveals "<<dis<<" largestArea "<<maxArea
            <<" verified "<<verified<<" staleChanged "<<mismatch<<"\n";
        cout<<"joint clips "<<build.clips<<" vertices "<<build.vertices<<" projections "<<build.projections
            <<" separateFillClips "<<publish.clips<<" separateFillVertices "<<publish.vertices<<"\n";
        cout<<"method linearRMS codeRMS peak adjacentRMS falseDark spill fanTriangles shadows density\n";
        for(int k=0;k<6;k++)score[k].print(array<string,6>{
            "refDelta","joint6","joint1","smear","one64","both16"}[k],cost[k],k>=4?reps:1);
        cout<<flush;
    }
    cout<<"retained frame slots "<<F<<" bytes "<<sizeof(saved)<<"\n";
    return 0;
}
} // namespace bounce
int main(int argc,char**argv){
    if(argc!=2)return 2;
    string cmd=argv[1];
    cout<<fixed<<setprecision(8);
    if(cmd=="bounce"||cmd=="stale")return bounce::run(cmd=="stale");
    return 2;
}
