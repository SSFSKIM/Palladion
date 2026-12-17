#pragma once
#include "resolve.h"
struct Measure {
    I count=0,pairs=0,bad=0,flips=0,streak=0,longest=0;
    double sum=0,mean=0,adj=0,peak=0,prev=0;
    bool active=false;
    array<double,frames> coherent{};
    array<int,frames> n{};
    vector<double> jump;
    void add(int frame,bool edge,double e) {
        if(!frame || !edge) {active=false;streak=0;}
        if(!edge) return;
        ++count;mean+=e;sum+=e*e;peak=max(peak,abs(e));
        coherent[frame]+=e;++n[frame];
        if(active) {
            double d=e-prev;
            ++pairs;
            adj+=d*d;
            flips+=e*prev<0 && abs(d)>8;
            jump.push_back(abs(d));
        }
        active=true;prev=e;
        bad+=abs(e)>4;
        streak=abs(e)>4?streak+1:0;
        longest=max(longest,streak);
    }
    void report(const char* title) {
        assert(pairs);
        size_t i=jump.size()*95/100;
        nth_element(jump.begin(),jump.begin()+i,jump.end());
        double c=0;
        for(int f=1;f<frames;f++) {
            assert(n[f] && n[f-1]);
            c+=sq(coherent[f]/n[f]-coherent[f-1]/n[f-1]);
        }
        cout<<title<<" n="<<count<<" bias="<<mean/count<<" rms="<<sqrt(sum/count)<<" peak="<<peak
            <<" adj="<<sqrt(adj/pairs)<<" p95="<<jump[i]<<" flip%="<<100.*flips/pairs
            <<" over4%="<<100.*bad/count<<" streak="<<longest<<" commonAdj="<<sqrt(c/(frames-1))<<endl;
    }
};
void runShot(const Shot& s,const Layout& stock,const Layout& old,const Layout& joint) {
    cout<<"shot="<<s.name<<" frames="<<frames<<endl;
    Measure metrics[12],open[3],sensitivity;
    Bill bills[3]{};
    for(int y=0;y<H;y++) for(int x=0;x<W;x++) {
        auto packed=cache(s.ink(x,y,0),joint);
        for(int f=0;f<frames;++f) {
            double cover=s.ink(x,y,f+.25).area;
            bool edge=cover>1e-8 && cover<1-1e-8;
            auto a=fresh(stock,s,x,y,f);
            auto b=fresh(old,s,x,y,f);
            auto c=fresh(joint,s,x,y,f,0,s.move?nullptr:&packed);
            auto nominal=c;
            for(int j=0;j<8;++j) nominal[j].b=a[j].b;
            double ref=255*enc(reference(s,x,y,f));
            double base=resolve(s,a,Exact,edge?&bills[0]:nullptr);
            double oldCode=resolve(s,b,Exact,edge?&bills[1]:nullptr);
            double candidate=resolve(s,c,Exact,edge?&bills[2]:nullptr);
            if(!s.move) {
                auto raw=fresh(joint,s,x,y,f);
                for(int j=0;j<8;j++) if(raw[j].n!=c[j].n || raw[j].b!=c[j].b)
                    throw runtime_error("inexact static Y5");
                if(resolve(s,raw)!=candidate) throw runtime_error("changed cached code");
            }
            if(edge && s.move) sensitivity.add(f,true,255*enc(reference(s,x,y,f,96))-ref);
            else if(s.move) sensitivity.add(f,false,0);
            auto m=fresh(joint,s,x,y,f,.5,s.move?nullptr:&packed);
            double codes[]={base,oldCode,candidate,resolve(s,nominal),resolve(s,c,Detached),
                            resolve(s,c,Pool),resolve(s,c,Mass),resolve(s,m),resolve(s,m,Mass),
                            s.move?ref:splitView(s,c,x,y,f),resolve(s,nominal)-candidate+ref,
                            resolve(s,c,Detached)-candidate+ref};
            for(int i=0;i<12;++i) metrics[i].add(f,edge,codes[i]-ref);
            for(int i=0;i<3;++i) open[i].add(f,cover==0,codes[i]-ref);
        }
    }
    const char* names[]={"stock","previous","joint","stale","detached","pool","mass","mid","midMass",
                         "viewOnly","staleVsJoint","detachedVsJoint"};
    for(int i=0;i<12;++i) if(!(s.move && i==9)) metrics[i].report(names[i]);
    if(s.move) sensitivity.report("time");
    for(int i=0;i<3;++i) {
        cout<<"clear ";open[i].report(names[i]);
        auto& b=bills[i];
        cout<<"edge "<<names[i]<<" runs="<<b.runs<<" views="<<b.views
            <<" mixed="<<b.mixed<<" needLanes="<<b.reads<<" zero="<<b.zero<<endl;
    }
}
void series() {
    Layout stock(original,false),old(reflected,false),joint(choose(),true);
    for(Shot s:{
        Shot{"slow",.101,0,1.35,1,1,0},
        Shot{"oblique",.61,.417,1.35,1,1,0},
        Shot{"hdr",.61,.417,1.35,12,1,0},
        Shot{"fade",.61,.417,1.35,12,.75,0},
        Shot{"fast",2.18,-.75,2.7,12,1,0},
        Shot{"linked",.15625,0,1.35,12,1,.15625},
        Shot{"cross",-.61,.417,1.35,12,1,.15625}})
        runShot(s,stock,old,joint);
}