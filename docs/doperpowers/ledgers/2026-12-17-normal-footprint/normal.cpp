// FOOT1: opaque normal-mapped plane, orthographic, no displacement or occlusion.
#include "../2026-12-17-shot-ggx/film.h"
constexpr double tau=2*kPi,tilt=.36;
constexpr int N=64,K=8;
constexpr V pole{0,0,1};
V eye=pole;
V slope(double p,double t=tilt){return V{cos(p),sin(p),0}*tan(t);}
V normal(V s){return normalize(pole+s);}
V light(double p){
    V h=normal(slope(p));
    return h*(2*dot(eye,h))-eye;
}
Material mat(double r){return {{.18,.18,.18},{},1,r};}
V value(V s,V lamp,double rough=.35){return shade(mat(rough),normal(s),eye,lamp).total();}
V film(V y){return Film{y,1}.code();}
V quant(V x){return each(x,[](double y){return floor(y+.5);});}
using Moment=array<double,5>;
Moment moments(V s){return {s.x,s.y,s.x*s.x,s.x*s.y,s.y*s.y};}
// Eight equally weighted ring sites pushed through a covariance square root.
// The slopes reproduce the measured first two moments, including covariance.
V cubature(Moment m,V lamp,double r=.35,long* back=nullptr){
    double a=sqrt(max(0.,m[2]-sq(m[0])));
    double b=a>1e-12?(m[3]-m[0]*m[1])/a:0.;
    double c=sqrt(max(0.,m[4]-sq(m[1])-b*b));
    V sum{};
    for(int j=0;j<K;j++){
        double p=tau*(j+.25)/K,x=sqrt(2.)*cos(p),y=sqrt(2.)*sin(p);
        V s{m[0]+a*x,m[1]+b*x+c*y,0};
        if(back&&dot(eye,normal(s))<=0)++*back;
        sum=sum+value(s,lamp,r);
    }
    return sum/K;
}
void symmetry(int count,double r){
    V gap{};double roundGap=0,approx=0,check=0;
    for(int j=0;j<128;j++){
        V code[2]{};
        for(int i=0;i<2;i++){
            Moment m{};V result{};
            for(int k=0;k<count;k++){
                V s=slope(tau*(k+.5*i)/count);
                auto q=moments(s);
                for(int h=0;h<5;h++)m[h]+=q[h]/count;
                for(int t=0;t<8;t++)
                    result=result+value(s,light(tau*(j+.5*((t+.5)/8-.5))/128),r)/(8*count);
            }
            Moment common{0,0,.5*sq(tan(tilt)),0,.5*sq(tan(tilt))};
            for(int h=0;h<5;h++)check=max(check,abs(m[h]-common[h]));
            code[i]=film(result);
            V pred{};
            for(int t=0;t<8;t++)
                pred=pred+cubature(common,light(tau*(j+.5*((t+.5)/8-.5))/128),r)/8;
            approx=max(approx,peak(code[i]-film(pred)));
        }
        V d=code[0]-code[1];
        if(peak(d)>peak(gap))gap=d;
        roundGap=max(roundGap,peak(quant(code[0])-quant(code[1])));
    }
    assert(check<1e-14);
    if(count==4&&r==.35)assert(roundGap>5);
    cout<<"spokes "<<count<<" rough "<<r<<" momentDiff "<<check<<" halfGap "<<peak(gap)/2
        <<" byteGap "<<roundGap<<" cubaturePeak "<<approx<<endl;
}
struct Box {double x,y,w,h;};
template<int L,typename Storage> struct Area {
    using Row=array<double,L>;
    using Packed=array<Storage,L>;
    vector<Packed> tab=vector<Packed>((N+1)*(N+1));
    const Packed& at(int x,int y)const{return tab[y*(N+1)+x];}
    // High precision build scratch. Round once per stored prefix.
    array<Row,N+1> previous{};
    Row partial{};
    void push(int x,int y,Row v){
        if(!x)partial={};
        for(int i=0;i<L;i++){
            partial[i]+=v[i];
            previous[x+1][i]+=partial[i];
            tab[(y+1)*(N+1)+x+1][i]=Storage(previous[x+1][i]);
        }
    }
    Row point(double x,double y)const{
        int i=int(x),j=int(y);
        assert(i>=0&&j>=0&&i<N&&j<N);
        double a=x-i,b=y-j;
        Row r;
        for(int k=0;k<L;k++)
            r[k]=(at(i,j)[k]*(1-a)+at(i+1,j)[k]*a)*(1-b)
                 +(at(i,j+1)[k]*(1-a)+at(i+1,j+1)[k]*a)*b;
        return r;
    }
    Row mean(Box b)const{
        auto q=point(b.x+b.w,b.y+b.h),u=point(b.x,b.y+b.h),v=point(b.x+b.w,b.y),w=point(b.x,b.y);
        for(int i=0;i<L;i++)q[i]=(q[i]-u[i]-v[i]+w[i])/(b.w*b.h);
        return q;
    }
};
struct Summary {
    double high=0,sum=0,adj=0;
    V prev{};
    int n=0,bad=0;
    void add(V goal,V y){
        V truth=film(goal),pred=film(y),d=pred-truth;
        high=max(high,peak(d));sum+=dot2(d);
        bad+=peak(quant(pred)-quant(truth))>1;
        if(n)adj+=dot2(d-prev);
        prev=d;++n;
    }
    void print(string name)const{
        cout<<name<<" rms "<<sqrt(sum/(3*n))<<" peak "<<high
            <<" adjacent "<<sqrt(adj/(3*(n-1)))<<" gt1 "<<bad<<"\n";
    }
};
struct Map {
    array<V,N*N> s;
    array<V,K> centroids;
    Area<5,float> mom;
    Area<K,uint16_t> mass;
    long distances=0;
    int nearest(V p){
        double best=1e30;int j=-1;
        for(int i=0;i<K;i++){
            ++distances;
            double d=dot2(p-centroids[i]);
            if(d<best){j=i;best=d;}
        }
        return j;
    }
    explicit Map(bool curved){
        for(int y=0;y<N;y++)for(int x=0;x<N;x++){
            int label=2*((x%2)+2*(y%2))+(x>=N/2);
            double p=tau*label/K+.27;
            if(curved){
                p=tau*((x*3+y*5+(x/7)*(y/5))%8)/K+.27;
                p+=.31*sin(.21*x+.43*y)+.15*sin(.71*x-.57*y);
                s[y*N+x]=slope(p,.32+.15*cos(.36*x+.19*y));
            }else s[y*N+x]=slope(p);
        }
        // Farthest-first and five Lloyd passes in slope coordinates.
        centroids[0]=s[0];
        for(int i=1;i<K;i++){
            double high=-1;
            for(auto p:s){
                double d=1e30;
                for(int j=0;j<i;j++){++distances;d=min(d,dot2(p-centroids[j]));}
                if(d>high){high=d;centroids[i]=p;}
            }
        }
        for(int t=0;t<5;t++){
            array<V,K> sums{};array<int,K> count{};
            for(auto p:s){int i=nearest(p);sums[i]=sums[i]+p;++count[i];}
            for(int i=0;i<K;i++)if(count[i])centroids[i]=sums[i]/count[i];
        }
        for(int y=0;y<N;y++)for(int x=0;x<N;x++){
            V p=s[y*N+x];
            mom.push(x,y,moments(p));
            array<double,K> m{};m[nearest(p)]=1;mass.push(x,y,m);
        }
    }
    struct Eval {array<V,5> y{};long refs=0,back=0;double minCos=1;};
    Eval frame(int j,int steps,bool directOnly=false)const{
        Eval z;
        for(int t=0;t<steps;t++){
            double a=tau*(j+.5*((t+.5)/steps-.5))/96;
            Box b{24+17*sin(a*2+.1),25+18*cos(a*3+.7),12.75,10.4};
            if(eye.x)b={16+14*sin(2*a+.1),30+24*cos(3*a+.7),31.25,1.15};
            V l=light(eye.x?2*sin(a):a);
            assert(l.z>0);
            double total=0;
            for(int y=int(b.y);y<b.y+b.h;y++)for(int x=int(b.x);x<b.x+b.w;x++){
                double w=(min(x+1.,b.x+b.w)-max(double(x),b.x))
                        *(min(y+1.,b.y+b.h)-max(double(y),b.y))/(b.w*b.h);
                V p=s[y*N+x];
                z.minCos=min(z.minCos,dot(normal(p),eye));
                z.y[0]=z.y[0]+value(p,l)*(w/steps);total+=w;++z.refs;
            }
            assert(abs(total-1.)<1e-12);
            if(directOnly)continue;
            auto pr=mass.mean(b);
            assert(abs(accumulate(pr.begin(),pr.end(),0.)-1)<1e-12);
            for(int k=0;k<K;k++)z.y[1]=z.y[1]+value(centroids[k],l)*(pr[k]/steps);
            z.y[2]=z.y[2]+cubature(mom.mean(b),l,.35,&z.back)/steps;
            // Fresh deterministic 2D strata, fixed within the footprint.
            for(int n:{8,64})for(int k=0;k<n;k++){
                int rev=0;
                for(int bit=1;bit<n;bit*=2)rev=rev*2+bool(k&bit);
                int x=int(b.x+b.w*((k+.5)/n)),y=int(b.y+b.h*((rev+.5)/n));
                int i=n==8?3:4;
                z.y[i]=z.y[i]+value(s[y*N+x],l)/(steps*n);
            }
        }
        return z;
    }
};
void motion(bool curved){
    Map map(curved);
    auto a=sizeof(map.mass.tab[0])*map.mass.tab.size()+sizeof(map.centroids);
    auto b=sizeof(map.mom.tab[0])*map.mom.tab.size();
    assert(a<=b);
    cout<<"curved "<<curved<<" distanceTests "<<map.distances<<" massBytes "<<a<<" momentBytes "<<b<<endl;
    for(bool graze:{false,true}){
        eye=graze?V{sin(1.075),0,cos(1.075)}:pole;
        array<Summary,5> stats{};
        long work=0,back=0;double minCos=1,exactErr=0,delta=0;
        for(int j=0;j<96;j++){
            auto x=map.frame(j,8),ref=map.frame(j,64,true);
            auto dense=map.frame(j,128,true);
            delta=max(delta,peak(film(dense.y[0])-film(ref.y[0])));
            work+=x.refs;minCos=min(minCos,ref.minCos);back+=x.back;
            exactErr=max(exactErr,peak(film(x.y[0])-film(x.y[1])));
            for(int i=0;i<5;i++)stats[i].add(ref.y[0],x.y[i]);
        }
        assert(minCos>0);
        cout<<"grazing "<<graze<<" touched "<<work<<" minNV "<<minCos<<" massSameRate "<<exactErr
            <<" covBack "<<back<<" rate128 "<<delta<<endl;
        const char* names[]={"time8","mass8","cov8","points8","points64"};
        for(int i=0;i<5;i++)stats[i].print(names[i]);
        if(!curved)assert(exactErr<1e-8);
    }
}
#include "repeat.h"
int main(int argc,char** argv){
    if(argc==2&&string(argv[1])=="repeat"){repeatStudy();return 0;}
    if(argc!=2||string(argv[1])!="normal")return 2;
    cout<<setprecision(9);
    symmetry(4,.35);symmetry(8,.35);symmetry(4,.9);
    motion(false);motion(true);
}
