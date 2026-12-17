#pragma once
// GLINT1: fit a single held pose of a rigid glossy arc. A missing lamp
// is the sole change between the two complete candidate evaluations.
namespace glint {
using many::Weight;
using many::kernel;
constexpr double radius=512,halfArc=.16,central=.96,offset=.24;
constexpr int frames=25;
constexpr float levels[]={.12f,.16f,.20f,.24f,.28f,.32f,.35f,.40f,.46f};
constexpr int before=6,after=3;
struct Rig {
    int r,i,j,k;
    void print()const{
        cout<<" rough "<<levels[r]<<" power "<<.25*i<<"/"<<.25*j<<"/"<<.25*k;
    }
};
V direction(double a){return fp({sin(a),0,cos(a)});}
const array<V,3> lamps={direction(central-offset),direction(central+offset),direction(central)};
const V eye{0,0,1};
double energy(int lamp,int k){return stored(.25*k*(lamp==2?cos(offset):1.));}
double angle(int x,double t){return asin((x+.5-(128+3.25*t))/radius);}
double instant(int f,int j,int n){return f?f+.5*((j+.5)/n-.5):0.;}
bool interior(int x,int frame){
    // Only sites on the arc throughout the box shutter. The coordinate
    // in material space is monotone; both extrema are endpoints.
    for(double t:{frame?frame-.25:0.,frame?frame+.25:0.})
        if(abs(angle(x,t)-.024*t)>halfArc)return false;
    return true;
}
Factor site(double theta,int r){
    Material m{{.18f,.18f,.18f},{},1,levels[r]};
    return capture(m,direction(theta),eye);
}
V code(V s){return encode(many::Series::view(s));}
V bytes(V v){return each(v,[](double x){return floor(x+.5);});}
struct Value {V scene,display;double spec;};
Value render(int x,int frame,int n,Rig state){
    V total{};
    double spec=0;
    for(int j=0;j<n;j++){
        auto f=site(angle(x,instant(frame,j,n)),state.r);
        V s=f.base;
        int k[]={state.i,state.j,state.k};
        for(int a=0;a<3;a++){
            double e=energy(a,k[a]);
            s=fp(s+kernel(f,lamps[a])(scalar(e)));
            // Separate linear specular diagnostic, before half packing;
            // it is never observed during fitting.
            spec+=e*shade(f.material,f.normal,f.eye,lamps[a]).spec.x/E.x;
        }
        total=fp(total+halfRGB(s));
    }
    total=total/n;
    return {total,code(total),spec/n};
}
struct Cached {
    V base;
    V add[3][17];
    explicit Cached(const Factor& f):base(f.base){
        for(int j=0;j<3;j++){
            auto w=kernel(f,lamps[j]);
            for(int k=0;k<=16;k++)add[j][k]=w(scalar(energy(j,k)));
        }
    }
    V at(Rig q)const{
        return halfRGB(fp(fp(fp(base+add[0][q.i])+add[1][q.j])+add[2][q.k]));
    }
};
struct Fit {
    Rig choice{};
    double cost=1e100;
    int ties=0;
    void consider(Rig q,double loss,bool unique){
        if(loss<cost){cost=loss;choice=q;ties=1;}
        else if(unique&&loss==cost)++ties;
    }
};
struct Candidate {
    const char* name;
    Fit winner;
    bool display;
};
vector<Candidate> train(Rig truth){
    vector<int> xs;
    vector<V> scene,display;
    for(int x=0;x<640;x++)if(interior(x,0)){
        xs.push_back(x);
        auto y=render(x,0,1,truth);
        scene.push_back(y.scene);display.push_back(bytes(y.display));
    }
    cout<<"fit n "<<xs.size()<<" truth";truth.print();cout<<endl;
    vector<Candidate> items;
    for(bool restored:{false,true}){
        Fit all[2],fixed[2],legacy[2];long count=0;
        for(int r=0;r<int(size(levels));r++){
            vector<Cached> table;
            for(auto x:xs)table.emplace_back(site(angle(x,0),r));
            for(int i=0;i<=16;i++)for(int j=0;j<=16;j++)for(int k=0;k<=16;k++){
                // Identical enumeration: disabled column carries zero no
                // matter the requested value. Exclude duplicates in ties.
                Rig q{r,i,j,restored?k:0};
                double loss[2]{};
                for(size_t h=0;h<xs.size();h++){
                    auto sum=table[h].at(q);
                    loss[0]+=dot2(sum-scene[h]);
                    loss[1]+=dot2(bytes(code(sum))-display[h]);
                }
                ++count;
                for(int a=0;a<2;a++){
                    all[a].consider(q,loss[a],restored||!k);
                    if(r==truth.r)fixed[a].consider(q,loss[a],restored||!k);
                    if(r==before)legacy[a].consider(q,loss[a],restored||!k);
                }
            }
        }
        cout<<"restored "<<restored<<" budget "<<count<<" pixelTests "<<count*xs.size()
            <<" kernels "<<xs.size()*size(levels)*3<<endl;
        for(int a=0;a<2;a++){
            if(restored)assert(!all[a].cost&&!fixed[a].cost);
            for(auto fit:{&all[a],&fixed[a],&legacy[a]}){
                const char* model=fit==&all[a]?"free":fit==&fixed[a]?"trueR":"priorR";
                cout<<model<<" domain "<<(a?"rgb8":"scene");
                fit->choice.print();
                cout<<" ties "<<fit->ties<<" rms "<<sqrt(fit->cost/(3*xs.size()))<<endl;
            }
            items.push_back({restored?(a?"restoredRGB8":"restoredScene"):(a?"missingRGB8":"missingScene"),all[a],a!=0});
            if(!restored)items.push_back({a?"knownRGB8":"knownScene",fixed[a],a!=0});
        }
    }
    return items;
}
struct Error {
    double linear=0,energy=0,peakCode=0,ss=0,rounded=0;
    long count=0,wrong=0,big=0;
    void add(Value a,Value b){
        linear+=dot2(a.scene-b.scene);energy+=dot2(a.scene);
        auto e=bytes(a.display)-bytes(b.display);
        rounded+=dot2(e);wrong+=peak(e)>0;big+=peak(e)>1;
        peakCode=max(peakCode,peak(a.display-b.display));
        ss+=dot2(a.display-b.display);++count;
    }
    void print()const{
        cout<<" n "<<count<<" rel "<<sqrt(linear/energy)<<" byteRms "<<sqrt(rounded/(3*count))
            <<" rms "<<sqrt(ss/(3*count))<<" peak "<<peakCode<<" wrong "<<wrong<<" gt1 "<<big;
    }
};
struct Maximum {
    double s=-1;
    int at=-1;
    void add(double y,int x){if(y>s){s=y;at=x;}}
};
void test(Rig truth,const Candidate& fit){
    Error held,still,rate;
    int worst=0,farthest=0,displaced=0;
    double motion=0;
    vector<V> prev(640);
    int adjacent=0;
    for(int t=0;t<=frames;t++){
        Maximum a,b,l,m;
        for(int x=0;x<640;x++)if(interior(x,t)){
            auto y=render(x,t,t?8:1,truth),z=render(x,t,t?8:1,fit.winner.choice);
            if(!t)still.add(y,z);
            else{
                held.add(y,z);
                if(t>1&&interior(x,t-1)){
                    motion+=dot2(z.display-y.display-prev[x]);++adjacent;
                }
                prev[x]=z.display-y.display;
                if(t==20){
                    rate.add(y,render(x,t,64,truth));
                    rate.add(z,render(x,t,64,fit.winner.choice));
                }
            }
            a.add(y.spec,x);b.add(z.spec,x);
            l.add(y.display.x,x);m.add(z.display.x,x);
        }
        // Count displacement only with the true key maximum geometrically
        // inside the arc over the full exposure. No extrapolated peak.
        if(t>=14&&t<=25){
            int d=abs(a.at-b.at);
            if(d>worst){worst=d;farthest=t;}
            displaced+=d>=8;
        }
        if(t==20){
            cout<<"probe20 "<<fit.name<<" specX "<<a.at<<"/"<<b.at<<" spec "<<a.s<<"/"<<b.s
                <<" redX "<<l.at<<"/"<<m.at<<" red "<<l.s<<"/"<<m.s
                <<" ratePeak "<<rate.peakCode<<endl;
        }
    }
    double loss=fit.display?still.rounded:still.linear;
    assert(loss==fit.winner.cost);
    cout<<"still "<<fit.name;still.print();cout<<"\n";
    cout<<"motion "<<fit.name;held.print();
    cout<<" adjacent "<<sqrt(motion/(3*adjacent))<<" maxDx "<<worst<<" frame "<<farthest
        <<" displaced8 "<<displaced<<"/12"<<endl;
}
} // namespace glint
#ifdef REVIEW
#include "review.h"
#else
int main(int argc,char** argv){
    if(argc!=2||string(argv[1])!="glint")return 2;
    cout<<setprecision(8);
    glint::Rig edit{glint::after,1,2,12},unchanged{glint::before,1,2,12};
    auto a=glint::train(edit),b=glint::train(unchanged);
    for(auto* t:{&edit,&unchanged}){
        cout<<"validation rough "<<glint::levels[t->r]<<endl;
        for(auto& candidate:(t==&edit?a:b))glint::test(*t,candidate);
    }
}
#endif
