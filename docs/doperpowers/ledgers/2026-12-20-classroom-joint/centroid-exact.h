#pragma once
// Included inside room::centroid. Fractions are used only for contested
// sites, never in the render path. Disagreements remain visible even
// when bounded; do not erase an owner because of a mass threshold.
struct Escalation {
    using Regions=Partition::Regions;
    long calls=0,rawFailures=0,primaryFailures=0,largeRelative=0,certified=0;
    double largest=0,ratioMass=0,maxW=0,maxRGB=0;

    static Regions exact(const bd::Pieces& pieces,const bd::Edges& edges){
        // max_digits10 -> Python float -> Fraction.from_float, preserving
        // the dyadic inputs. Re-round only completed positive triangles.
        cout<<std::setprecision(17)<<"centroidOracle "<<edges.size()<<" "<<pieces.size();
        for(auto e:edges)cout<<" "<<e.a.x<<" "<<e.a.y<<" "<<e.b.x<<" "<<e.b.y<<" "<<e.weight;
        for(auto& piece:pieces){
            cout<<" "<<piece.face<<" "<<piece.polygon.size();
            for(P p:piece.polygon)cout<<" "<<p.x<<" "<<p.y;
        }
        cout<<std::setprecision(15)<<std::endl;
        Regions out;
        size_t n=0;
        check(bool(std::cin>>n)&&n>0&&n<=1000000,"exact support answer");
        for(size_t i=0;i<n;++i){
            int id;
            TriangleQ t{};
            check(bool(std::cin>>id>>t.area>>t.a.x>>t.a.y>>t.b.x>>t.b.y>>t.c.x>>t.c.y)&&
                  t.area>0&&std::isfinite(t.area),"bad exact triangle");
            auto& r=out[id];
            r.triangles.push_back(t);
            r.area+=t.area;
            r.x+=t.area*(t.a.x+t.b.x+t.c.x)/3;
            r.y+=t.area*(t.a.y+t.b.y+t.c.y)/3;
        }
        return out;
    }
    static double mass(const Regions& rows,int id,double z){
        auto i=rows.find(id);
        return i==rows.end()?0:double(i->second.area/z);
    }
    static double weight(const vector<Owner>& owners,int id){
        for(auto o:owners)if(o.id==id)return o.mass;
        return 0;
    }
    static bool sameIDs(const vector<Owner>& owners,const Regions& rows){
        return owners.size()==rows.size()&&std::all_of(owners.begin(),owners.end(),
            [&](Owner o){return rows.count(o.id)!=0;});
    }
    double audit(Regions& raw,const vector<Owner>& owners,double z,const bd::Pieces& pieces,
                 const bd::Edges& edges,Pixel p,int slot,bool negative){
        bool rawOK=sameIDs(owners,raw),outlier=false;
        for(auto o:owners){
            double m=mass(raw,o.id,z);
            if(m>0&&std::abs(m-o.mass)>.01*o.mass){
                ++largeRelative;outlier=true;
                ratioMass=std::max({ratioMass,m,o.mass});
            }
        }
        if(rawOK&&!outlier&&!negative)return 0;
        ++calls;
        auto rational=exact(pieces,edges);
        bool primaryOK=sameIDs(owners,rational);
        rawFailures+=!rawOK;primaryFailures+=!primaryOK;
        std::set<int> ids;
        for(auto o:owners)ids.insert(o.id);
        for(auto& it:raw)ids.insert(it.first);
        for(auto& it:rational)ids.insert(it.first);
        double disputed=0;
        for(int id:ids){
            double a=weight(owners,id),b=mass(raw,id,z),c=mass(rational,id,z);
            bool mismatch=!a||!b||!c;
            if(mismatch||std::abs(a-b)>.01*a||std::abs(a-c)>.01*a){
                cout<<"centroidWitness p="<<p.first<<","<<p.second<<" slot="<<slot<<" id="<<id
                    <<" All="<<a<<" raw="<<b<<" exactOverAllZ="<<c
                    <<" rawIDs="<<rawOK<<" primaryIDs="<<primaryOK<<'\n';
                // Charge the whole disputed owner, not just the deficit.
                // A ratio alert with matching IDs still keeps All's
                // weight and gets an exact shape, not an omitted term.
                if(mismatch)disputed+=std::max({a,b,c});
            }
        }
        largest=std::max(largest,disputed);
        raw=std::move(rational);
        return disputed;
    }

    // Bound the unknown aggregate signal from ALL disputed mass at
    // the last pre-run addition. For this shader |albedo|<=2, alpha
    // >=.1, |F|<=2, D<=1/(pi*.01), nl*Smith<=1/(2*alpha),
    // |energy|<=3 and |env|<=1 imply |L|<4096/component. Allow both
    // addition/removal and re-normalization, and centroid subtraction.
    // If both endpoints of the interval round back to the same input,
    // all subsequent film, over, codes and byte operations are identical.
    void bound(double disputed,const Light& original,const Change& change){
        if(disputed==0)return;
        check(disputed>0&&disputed<.25,"macroscopic support disagreement");
        double w=16*disputed,rgb=4096*w;
        auto stable=[](double x,double e){return x-e==x&&x+e==x;};
        check(stable(original.alpha,w),"unbounded support perturbation to W");
        for(int k=0;k<Arms;++k){
            V x=k==All?original.base:original.base+change[k];
            for(int i=0;i<3;++i)check(stable(x[i],rgb),"unbounded support perturbation to RGB");
        }
        maxW=std::max(maxW,w);maxRGB=std::max(maxRGB,rgb);++certified;
    }
    void print()const{
        cout<<"centroidAudit retries="<<calls<<" rawSupportFailures="<<rawFailures
            <<" primarySupportFailures="<<primaryFailures<<" relativeOver1pct="<<largeRelative
            <<" strictRaw="<<(rawFailures?"FAIL":"PASS")<<" strictPrimary="<<(primaryFailures?"FAIL":"PASS")
            <<" ratioMass="<<ratioMass<<" disputedPeak="<<largest<<" boundedSteps="<<certified
            <<" maxWRadius="<<maxW<<" maxRGBRadius="<<maxRGB<<" postAddCodeBound=0\n";
    }
};

inline void boundControls(){
    Escalation test;
    Light x;
    x.alpha=1;x.base={.125,.25,.5};
    test.bound(0x1p-170,x,Change{});
    bool rejected=false;
    try{test.bound(0x1p-60,x,Change{});}catch(const std::runtime_error&){rejected=true;}
    check(rejected&&test.certified==1,"support certificate missed a material interval");
    cout<<"centroidBoundControls subULP=1 exposedIntervalRejected=1\n";
}
