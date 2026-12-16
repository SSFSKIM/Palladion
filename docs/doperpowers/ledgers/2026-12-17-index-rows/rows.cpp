// A pinned template against dynamic D16 I. Model, not a package evaluator.
#define INDEX_ROW_STUDY
#include "../2026-12-17-surface-factors/factor.cpp"
#include <set>

namespace {
using Indices=vector<U>;
// Specialized admission for the actual expression trees constructed
// here. A different expression is not admitted by sampling its flags.
bool rippleDomain(Kind kind,float time){
    // g is always a normalized parameter rectangle or a subset of it.
    // x,y <= 2.4 in magnitude (allow 3); q >= 0; sqrt(q+.25)
    // avoids the pole and the exp argument is nonpositive.
    return kind==Ripple && 0<=time && time<=9;
}
// Cell order and winding are defined by the producer. Generate templates
// independently of the pose. Instance k advances exactly one row of cells.
Indices layout(Grid g,bool row){
    U w=g.w;
    Indices out;
    for(int j=0;j<(row?1:g.h-1);j++)for(U x=0;x+1<w;x++){
        U a=w*j+x,b=a+1,d=b+w;
        array<U,6> tri={a,b,d,a,d,a+w};
        if(g.reverse){swap(tri[1],tri[2]);swap(tri[4],tri[5]);}
        out.insert(out.end(),tri.begin(),tri.end());
    }
    return out;
}
Indices indirect(U cells){
    // An unconditional fallback with no finite proof: only merge the
    // two anchor positions. The shader reads I using the emitted ordinal.
    Indices out;
    for(U i=0;i<cells;i++)for(U k:{0u,1u,2u,0u,4u,5u})out.push_back(6*i+k);
    return out;
}
struct Cost {
    I pulls=0,distinct=0,b16=0,b32=0,b128=0,lru=0;
    void add(const Indices& a,U instances=1){
        pulls+=instances*a.size();
        auto n=[&](U tris){
            vector<U> seen(*max_element(a.begin(),a.end())+1,~0u);
            I calls=0;
            for(U i=0;i<a.size();i++){
                U id=a[i],batch=i/(3*tris);
                if(seen[id]!=batch){seen[id]=batch;++calls;}
            }
            return calls*instances;
        };
        distinct+=n(a.size()/3);b16+=n(16);b32+=n(32);b128+=n(128);
        vector<U> cache;
        for(auto id:a){
            auto j=find(cache.begin(),cache.end(),id);
            if(j==cache.end()){
                lru+=instances;
                if(cache.size()==32)cache.pop_back();
            }else cache.erase(j);
            cache.insert(cache.begin(),id);
        }
    }
    void show(const char* label)const{
        cout<<label<<" corners "<<pulls<<" distinct "<<distinct<<" batch16 "<<b16
            <<" batch32 "<<b32<<" batch128 "<<b128<<" lru32 "<<lru<<endl;
    }
};
struct Test {
    Grid g;
    Indices row,whole,safe;
    I steps=0,invalid=0,drops=0,fallback=0,badHold=0,closed=0,pole=0,resetIds=0;
    Cost dynamic;
    explicit Test(Grid a):g(a),row(layout(a,true)),whole(layout(a,false)),safe(indirect(row.size()/6)){
        for(U i=0;i<whole.size();i++){
            U instance=i/row.size(),local=i%row.size();
            assert(whole[i]==instance*g.w+row[local]);
            assert(whole[i]<U(g.count()));
            U globalPrimitive=i/3;
            assert(globalPrimitive==instance*(row.size()/3)+local/3);
            resetIds+=i%3==0 && globalPrimitive!=local/3;
        }
    }
    void checkPose(const Stream& s,bool certified){
        // The analytical selector is decided before reading any flags.
        // Count counterfactual denials separately (for the hole control).
        assert(g.w==s.g.w && g.h==s.g.h && g.reverse==s.g.reverse);
        assert(whole.size()==s.index.size());
        ++steps;
        U seam=0;
        for(auto f:s.seams)seam|=f;
        closed+=!(seam&2)&&(seam&8);
        bool bad=false;
        for(auto f:s.f){
            pole+=bool(f&1);
            invalid+=bool(f&4);bad|=bool(f&4);
        }
        assert(!certified||!bad);
        fallback+=!certified;
        if(!certified||steps==1)dynamic.add(s.index);
        for(U j=0;j<whole.size();j++){
            U index=s.index[j],local=j%row.size(),instance=j/row.size();
            U k=instance*g.w+row[local];
            if(j%3==0)drops+=s.index[j+1]==index;
            if(!certified){
                assert(index==s.index[instance*row.size()+safe[local]]);
                continue;
            }
            // Equal source index also proves identical flag and seam reads.
            assert(k==index && whole[j]==index);
            assert(equal(s.p[k],s.p[index]) && equal(s.n[k],s.n[index]));
        }
    }
    void report(const char* name)const{
        Cost r,w,u;
        r.add(row,g.h-1);w.add(whole);u.add(safe,g.h-1);
        cout<<name<<" poses "<<steps<<" fallback "<<fallback<<" invalid "<<invalid<<" drops "<<drops
            <<" staleTriangles "<<badHold<<" seamV "<<closed<<" normalFallback "<<pole<<endl;
        cout<<"wholeB "<<4*whole.size()<<" rowB "<<4*row.size()<<" instances "<<g.h-1
            <<" resetIds "<<resetIds<<" boundaryVS "<<r.distinct-w.distinct<<endl;
        w.show("staticWhole");r.show("staticRow");u.show("indirectRow");
        dynamic.show(fallback?"dynamicAll":"dynamicOnce");
        assert(!fallback||fallback==steps);
        if(!fallback)assert(w.distinct==dynamic.distinct && w.b32==dynamic.b32 && w.lru==dynamic.lru);
    }
};
Stream surface(Grid g,float f,Kind kind){
    // Evaluate the same dual surface as the earlier arithmetic probe, but
    // over the scene's full-frame opening + s/8 schedule.
    Stream s(g);
    Count work;
    Time t{c(.75f*min(f/2,1.f)),c(2.4f*f),c(f)};
    for(int j=0;j<g.h;j++){
        auto a=angle(theta(g,j),work);
        for(int i=0;i<g.w;i++)
            emit(s,j*g.w+i,t,eval(radius(g,i),a,kind,false,work),kind,work);
    }
    s.finish();
    return s;
}
void exhaustive(){
    // Every 3x3 pattern in both orientations. Compare response functions
    // across *all* patterns; any two different functions need separate
    // indexed vertices when exact original indices are required.
    for(bool rev:{false,true}){
        Grid g{3,3,rev};
        auto fixed=layout(g,false),ord=indirect(4);
        vector<Indices> response(fixed.size());
        I changed=0,changedTriples=0;
        for(U bits=0;bits<512;bits++){
            Stream s(g);
            for(U i=0;i<9;i++)s.f[i]=(bits>>i&1)*4;
            s.finish();
            changed+=fixed!=s.index;
            for(U j=0;j<fixed.size();j++){
                response[j].push_back(s.index[j]);
                assert(s.index[j]==s.index[ord[j]]);
            }
            // A different degeneracy is insufficient for this contract.
            for(U j=0;j<fixed.size();j+=3){
                // Both halves cycle +x,+y,-diagonal. One source per
                // oriented edge, shared by adjacent triangles.
                bool forward=((j/3)%2==0)!=rev;
                array<U,3> t{};
                for(U l=0;l<3;l++){
                    U a=fixed[j+l],b=fixed[j+(l+(forward?1:2))%3];
                    assert(b==a+1 || b==a+3 || a==b+4);
                    t[l]=s.bad(a)?(s.bad(b)?0u:b):a;
                }
                if(s.index[j]==s.index[j+1]){
                    assert(t[0]==t[1]||t[1]==t[2]||t[0]==t[2]);
                    changedTriples+=!std::equal(t.begin(),t.end(),s.index.begin()+j);
                }else assert(std::equal(t.begin(),t.end(),s.index.begin()+j));
            }
        }
        set<Indices> classes(response.begin(),response.end());
        assert(classes.size()==20 && changed==511 && changedTriples);
        cout<<"masks reversed "<<rev<<" refused "<<changed<<" exactClasses "<<classes.size()
            <<" alternateDropsDifferent "<<changedTriples<<endl;
    }
}
}
int main(){
    exhaustive();
    assert(!rippleDomain(Twist,0) && !rippleDomain(Ripple,NAN) && !rippleDomain(Ripple,10));
    Test ripple({64,96});
    for(int frame=0;frame<540;frame++)for(int k=0;k<8;k++){
        float t=float((frame+k/8.)/60.);
        auto s=surface(ripple.g,t,Ripple);
        ripple.checkPose(s,rippleDomain(Ripple,t));
    }
    assert(ripple.closed==4320 && !ripple.drops && ripple.pole>0);
    ripple.report("expr_surface");
    Test bowl({40,40});
    Stream b(bowl.g);
    for(int j=0;j<40;j++)for(int i=0;i<40;i++){
        float u=-1.1f+2.2f*(i/39.f),v=-1.1f+2.2f*(j/39.f);
        b.push(40*j+i,{u,v,(u*u+v*v)/2.5f},{1,0,2*u/2.5f},{0,1,2*v/2.5f});
    }
    b.finish();bowl.checkPose(b,true);bowl.report("foundation_seams");
    Test reverse({73,59,true,true});
    reverse.checkPose(surface(reverse.g,1.3f,Ripple),rippleDomain(Ripple,1.3f));
    assert(!reverse.closed);reverse.report("reversed");
    Test hole({85,53});
    for(int f:{0,63,120,140,480}){
        Indices start;
        for(int k=0;k<8;k++){
            float t=float((f+k/8.)/60.);
            auto s=surface(hole.g,t,Hole);
            if(!k)start=s.index;
            for(U j=0;j<start.size();j+=3)
                hole.badHold+=!std::equal(start.begin()+j,start.begin()+j+3,s.index.begin()+j);
            hole.checkPose(s,rippleDomain(Hole,t));
        }
    }
    assert(hole.badHold && hole.invalid && hole.drops && hole.fallback==40);
    hole.report("hole");
    cout<<"OK"<<endl;
}
