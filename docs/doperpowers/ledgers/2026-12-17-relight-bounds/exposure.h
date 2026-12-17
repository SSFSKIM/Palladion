#pragma once
// SCALE1: distinguish physical lights from pre-exposed contributions.
namespace fit {
struct Scale {
    int ev=0,key=0,fill=0,sky=0,sphere=0;
    bool operator==(const Scale&)const=default;
    void print()const{cout<<ev<<":"<<key<<":"<<fill<<":"<<sky<<":"<<sphere;}
};
using Set=vector<Scale>;
double gain(double ev){return 1./(1.2*exp2(stored(ev)));}
V input(V physical,int step,double g){
    // Snapshot inputs rounded before the Tier-1 exposure calculation.
    return fp(fp(physical*exp2(step))*g);
}
struct Uniform {
    V key,fill,sky,emission;
    Uniform(Scale c,double base=0){
        double g=gain(base+c.ev);
        key=input(scalar(3.3),c.key,g);
        fill=input(scalar(.45),c.fill,g);
        sky=input({.08,.09,.11},c.sky,g);
        emission=input({6,2.4,.4},c.sphere,g);
    }
    double difference(const Uniform& u)const{
        return max({peak(key-u.key),peak(fill-u.fill),peak(sky-u.sky),peak(emission-u.emission)});
    }
};
bool emitter(const Factor& f){
    if(!peak(f.material.emission))return false;
    assert(!peak(f.material.emission-fp({6,2.4,.4})));
    return true;
}
struct Render {
    Result out;
    V display;
    uint32_t packed;
    explicit Render(Result r):out(r),display(code(r)),packed(pack(display)){}
};
struct Path {
    struct Term {many::Weight key,fill;V reflectance;bool luminous;};
    vector<Term> table;
    vector<Words> data;
    bool visible=false;
    void build(const Pixel& p,Pair l,Count& work){
        visible=false;table.clear();
        for(auto& f:p.factors){
            V f0=fp(scalar(.04));
            V rho=fp(fp(f.material.base*fp(scalar(1)-f0))+f0);
            Term t{kernel(f,l.a),kernel(f,l.b),rho,emitter(f)};
            table.push_back(t);visible|=t.luminous;
            work.tests+=2;work.lit+=(t.key.nl>0)+(t.fill.nl>0);
        }
    }
    Render eval(const Pixel& p,const Uniform& u,Count& work){
        data.clear();
        for(size_t i=0;i<table.size();i++){
            auto& t=table[i];float a=p.factors[i].alpha;
            auto base=fp(fp(u.sky*t.reflectance)+(t.luminous?u.emission:V{}));
            auto sum=fp(fp(base+t.key(u.key))+t.fill(u.fill));
            data.push_back(packHalf(fp(sum*a),a));
        }
        work.folds+=p.refs;++work.targets;
        return Render(fold(p,data));
    }
};
// Isolated, fully opaque, constant across all lanes and poses. Scene patch
// has only calibrated emission (black metal, lamps behind). Display patch
// contributes to O with W=0 and bypasses the view entirely.
struct Patch {
    double radiance;
    bool display=false;
    V linear(int ev)const{
        return halfRGB(display?fp(scalar(radiance)):input(scalar(radiance),0,gain(ev)));
    }
    V codes(int ev)const{
        return display?encode(linear(ev)):film.direct(linear(ev),1,{});
    }
    void show(const char* name)const{
        cout<<name<<" linearR/codeR";
        for(int i:{-1,0,1})cout<<" "<<linear(i).x<<"/"<<codes(i).x;
        cout<<"\n";
    }
};
struct Match {
    Scale x;
    bool full=true,hidden=true,linear=true,linHidden=true;
};
struct Metric {
    long bytes=0,scene=0;
    double peakCode=0,sum=0;
    void add(const Render& goal,const Render& got){
        bytes+=goal.packed!=got.packed;scene+=peak(goal.out.s-got.out.s)>0;
        peakCode=max(peakCode,peak(goal.display-got.display));
        sum+=dot2(goal.display-got.display);
    }
    void print(const char* name,long n)const{
        cout<<name<<" linearDiff "<<scene<<" pixelDiff "<<bytes<<" peak "<<peakCode<<" RMS "<<sqrt(sum/(3*n))<<"\n";
    }
};
void list(const char* label,const Set& s){
    cout<<label<<" n "<<s.size();
    for(auto x:s){cout<<" ";x.print();}
    cout<<"\n";
}
struct Ambiguity {
    Pair lights{.65};
    Set free,known,withheld;
    void solve(const Shot& rows){
        const Patch mid{.18},white{1024},unlit{.18,true};
        mid.show("knownMid");white.show("knownClipped");unlit.show("display");
        vector<Match> all;
        for(int ev:{-1,0,1})for(int a:{-1,0,1})for(int b:{-1,0,1})
            for(int s:{-1,0,1})for(int m:{-1,0,1})all.push_back({{ev,a,b,s,m}});
        for(int i:{-1,1}){
            Scale gauge{i,i,i,i,i};
            assert(Uniform(gauge).difference(Uniform(Scale{}))==0);
            assert(pack(mid.codes(i))!=pack(mid.codes(0)));
            assert(pack(white.codes(i))==pack(white.codes(0))&&white.linear(i).x!=white.linear(0).x);
            assert(!peak(unlit.codes(i)-unlit.codes(0)));
        }
        Count cost;
        Path path;
        long visible=0;
        for(auto& a:rows){
            path.build(a.p,lights,cost);visible+=path.visible;
            auto goal=path.eval(a.p,Uniform(Scale{}),cost);
            for(auto& m:all){
                if(!m.hidden&&!m.linHidden)continue;
                auto got=path.eval(a.p,Uniform(m.x),cost);
                bool pixel=goal.packed==got.packed,linear=!peak(goal.out.s-got.out.s);
                m.full&=pixel;m.linear&=linear;
                if(!path.visible){m.hidden&=pixel;m.linHidden&=linear;}
            }
        }
        cout<<"emitterSupport "<<visible<<" other "<<rows.size()-visible<<" solve";cost.print();
        Set lin,linMasked,knownSky,knownCamera,display,scene,clipped;
        for(auto m:all){
            if(m.linear)lin.push_back(m.x);
            if(m.linHidden&&!m.x.sphere)linMasked.push_back(m.x);
            if(m.hidden&&!m.x.sphere)withheld.push_back(m.x);
            if(!m.full)continue;
            auto x=m.x;free.push_back(x);
            if(!x.sphere)known.push_back(x);
            if(!x.sky)knownSky.push_back(x);
            if(!x.ev)knownCamera.push_back(x);
            for(auto [p,s]:{pair{unlit,&display},pair{mid,&scene},pair{white,&clipped}})
                if(pack(p.codes(x.ev))==pack(p.codes(0)))s->push_back(x);
        }
        list("linear",lin);list("bytes",free);list("knownSphere",known);list("knownSky",knownSky);
        list("knownCamera",knownCamera);list("knownSphereMasked",withheld);list("linearSphereMasked",linMasked);
        list("displayPatch",display);list("midPatch",scene);list("saturatedPatch",clipped);
        assert(free.size()>=3&&display==free&&clipped==free&&scene==knownCamera);
    }
    void check(const Shot& rows,const char* name){
        Count work;Path path;
        // Rebuild factors from geometry independently of the fit. Explicit
        // physical pairs: all flux scaled, just lamps, and known anchors.
        Metric gauge,reverseLock,lampsOnly,fixedSphere,nominal;
        double original=-log2(1.2);
        Uniform shifted({1,1,1,1,1},original),zero({},original);
        long flashWords=0,litPixels=0;
        for(auto& a:rows){
            path.build(a.p,lights,work);
            litPixels+=path.visible;
            auto goal=path.eval(a.p,Uniform(Scale{}),work);
            auto words=path.data;
            auto equiv=path.eval(a.p,Uniform({1,1,1,1,1}),work);
            assert(words==path.data);gauge.add(goal,equiv);
            reverseLock.add(goal,path.eval(a.p,Uniform({0,1,1,1,1}),work));
            lampsOnly.add(goal,path.eval(a.p,Uniform({1,1,1,0,0}),work));
            auto locked=path.eval(a.p,Uniform({1,1,1,1,0}),work);
            if(!path.visible)assert(locked.packed==goal.packed&&!peak(locked.out.s-goal.out.s));
            fixedSphere.add(goal,locked);
            auto ref=path.eval(a.p,zero,work);words=path.data;
            auto moved=path.eval(a.p,shifted,work);
            for(size_t i=0;i<words.size();i++)flashWords+=words[i]!=path.data[i];
            nominal.add(ref,moved);
        }
        cout<<name<<" support "<<litPixels<<" nominalUniformDiff "<<shifted.difference(zero)
            <<" nominalHalfDiff "<<flashWords<<" verify";work.print();
        gauge.print("scaleAll",rows.size());reverseLock.print("lockEV",rows.size());
        lampsOnly.print("scaleDirectOnly",rows.size());fixedSphere.print("fixSphere",rows.size());
        nominal.print("nominalEV",rows.size());
    }
    void reverse(const Shot& rows,const Set& survivors,bool lockEV){
        assert(!survivors.empty());
        Count work;Path path;
        long ambiguous=0,big=0;
        double width=0;
        for(auto& a:rows){
            path.build(a.p,lights,work);
            V lo=scalar(256),hi{};
            for(auto x:survivors){
                if(lockEV)x.ev=0;
                V v=path.eval(a.p,Uniform(x),work).display;
                lo={min(lo.x,v.x),min(lo.y,v.y),min(lo.z,v.z)};
                hi={max(hi.x,v.x),max(hi.y,v.y),max(hi.z,v.z)};
            }
            ambiguous+=pack(lo)!=pack(hi);big+=peak(bytes(hi)-bytes(lo))>1;
            width=max(width,peak(hi-lo));
        }
        cout<<"reverse n "<<survivors.size()<<" locked "<<lockEV<<" pixels "<<ambiguous
            <<" gt1 "<<big<<" width "<<width;
        work.print();
    }
};
} // namespace fit
int main(int argc,char** argv){
    if(argc!=2||string(argv[1])!="exposure")return 2;
    cout<<setprecision(10);
    World w;
    fit::Ambiguity a;
    {
        auto train=fit::capture(w,51);
        a.solve(train);a.check(train,"original");
    }
    auto blind=fit::capture(w,171);
    a.check(blind,"held");
    cout<<"unanchored\n";
    a.reverse(blind,a.free,false);
    a.reverse(blind,a.free,true);
    cout<<"knownSphere\n";
    a.reverse(blind,a.known,false);
    cout<<"knownSphereMasked\n";
    a.reverse(blind,a.withheld,false);
}
