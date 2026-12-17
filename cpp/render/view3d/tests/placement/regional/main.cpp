#include "schedule.h"

// Independent continuous reference at one pixel. Find the open gaps in
// front of each layer via x subdivision, using direct floating tents.
vector<double> reference(const Scene& s,int x,int y,int n) {
    vector<double> a(s.size()+1),left(s.size());
    vector<double> cuts;
    for(int j=0;j<n;j++) {
        double t=(j+.5)*256/n;
        cuts={double(x),double(x+1)};
        for(size_t i=0;i<s.size();i++) {
            auto v=s[i];
            double l=v.x+v.sign*9*max(0.,1-abs(t-v.center)/v.radius);
            left[i]=l;
            for(double u:{l,l+18}) if(x<u && u<x+1) cuts.push_back(u);
        }
        sort(cuts.begin(),cuts.end());
        for(size_t j=1;j<cuts.size();j++) {
            double mid=(cuts[j]+cuts[j-1])*.5;
            size_t k=0;
            for(size_t i=0;i<s.size();i++)
                if(s[i].y<=y && y<s[i].y+18 && left[i]<=mid && mid<left[i]+18) {
                    k=i+1;
                    break;
                }
            a[k]+=(cuts[j]-cuts[j-1])/n;
        }
    }
    return a;
}
double delta(const Image& a,const Image& b) {
    I peak=0;
    for(size_t i=0;i<a.mass.size();i++)
        for(int p=0;p<W*H;p++) peak=max(peak,abs(a.mass[i][p]-b.mass[i][p]));
    return double(peak)/norm;
}
void demand(bool ok,const char* msg) {
    if(!ok) throw runtime_error(msg);
}
void check() {
    for(int radius:{3,48}) {
        Box p{55,27,64,radius},q{55,27,192,radius};
        Bill c,d;
        auto same=render({p,p},Local,c);
        auto apart=render({p,q},Local,d);
        double a=same.read(2,77,36),b=apart.read(2,77,36);
        cout<<"phase radius="<<radius<<" same="<<a<<" apart="<<b
            <<" expected="<<radius/256.<<endl;
        demand(a==0 && b==radius/256.,"identical individual motion, different occlusion");
    }
    Scene cross{{55,27,76},{55,27,77}};
    Bill a,b;
    auto full=render(cross,Local,a),missing=render(cross,NoPairs,b);
    auto truth=reference(cross,80,36,65536);
    cout<<"cross rear="<<full.read(2,80,36)<<" direct="<<truth[2]
        <<" noPairs="<<missing.read(2,80,36)<<endl;
    demand(abs(full.read(2,80,36)-truth[2])<1e-6 &&
           abs(missing.read(2,80,36)-truth[2])>1e-4,"pair event missing or ineffective");
    Scene separate{{55,27,76},{1,0,12},{100,53,201}};
    Bill g,h,l;
    auto global=render(separate,Global,g);
    auto held=render(separate,Held,h);
    auto local=render(separate,Local,l);
    demand(global.mass==held.mass && global.mass==local.mass,"cold schedule difference");
    demand(h.records*3<g.records && l.records<=h.records,"still replaying whole frame");
    demand(local.read(1,77,36)==3./256,"lost narrow excursion");
    cout<<"check passed\n";
}
void run(string title,const Scene& s) {
    Bill g,h,l,u,m;
    auto global=render(s,Global,g);
    auto held=render(s,Held,h);
    auto local=render(s,Local,l);
    auto baseline=render(s,U8,u);
    auto missing=render(s,NoPairs,m);
    demand(global.mass==held.mass && global.mass==local.mass,"area discrepancy");
    demand(global.four==held.four,"hold altered point sampling");
    I point=0;
    int pos=0,actor=0;
    for(int i=0;i<=int(s.size());i++) for(int p=0;p<W*H;p++) {
        I err=abs(global.four[i][p]-local.four[i][p]);
        if(err>point) {point=err;pos=p;actor=i;}
    }
    double refine=0,peak=0;
    set<pair<int,int>> sites;
    for(auto a:s) {
        int y=a.y+9;
        for(int x:{a.x+4*a.sign,a.x+18+4*a.sign})
            if(0<=x && x<W && 0<=y && y<H) sites.emplace(x,y);
    }
    sites.emplace(pos%W,pos/W);
    for(auto [x,y]:sites) {
        auto a=reference(s,x,y,32768),b=reference(s,x,y,65536);
        for(size_t i=0;i<b.size();i++) {
            refine=max(refine,abs(a[i]-b[i]));
            peak=max(peak,abs(b[i]-local.read(i,x,y)));
        }
    }
    cout<<title<<" objects="<<s.size()<<" bins="<<l.bins<<" pairs="<<l.pairs
        <<" pieces="<<l.pieces<<" roots="<<l.roots<<" cuts="<<l.cuts
        <<" busy="<<l.busy<<" globalCuts="<<g.cuts<<"\n";
    g.report("global");
    h.report("held");
    l.report("local");
    u.report("U8");
    cout<<"U8err="<<delta(global,baseline)<<" noPairs="<<delta(global,missing)
        <<" pointDiff="<<double(point)/(8*T)<<" owner="<<actor<<" x="<<pos%W<<" y="<<pos/W
        <<" controls="<<sites.size()<<" refine="<<refine<<" direct="<<peak<<endl;
    demand(peak<1e-6 && refine<3e-6,"continuous control mismatch");
    if(title=="wide") demand(point>0,"no point-sampling falsifier");
}
void suite() {
    Scene sparse,staggered,wide,locked,crowd;
    for(int j=0;j<12;j++) {
        int x=1+32*(j%4),y=1+24*(j/4);
        Box a{x,y,16+20*j};
        if(j%3==0) sparse.push_back(a);
        staggered.push_back(a);
        wide.push_back({x,y,96+5*j,96});
        crowd.push_back({47+(j*7)%24,25+(j*5)%11,96+5*j,96,j%2?-1:1});
    }
    for(int j=0;j<20;j++) locked.push_back({27*(j%5),18*(j/5),128,96});
    run("sparse",sparse);
    run("staggered",staggered);
    run("wide",wide);
    run("crowd",crowd);
    run("locked",locked);
}
int main(int argc,char** argv) try {
    cout<<setprecision(10);
    if(argc==2 && string(argv[1])=="check") check();
    else if(argc==2 && string(argv[1])=="suite") suite();
    else return 2;
} catch(const exception& e) {
    cerr<<e.what()<<endl;
    return 1;
}
