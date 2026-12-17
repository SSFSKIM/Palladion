#pragma once
#include "motion.h"
constexpr Shot bars{"bars",2.18,-.75,2.7,12,1,.5,true};
Field fields(const Layout& joint,const Shot& s,int x,int y,int f) {
    Field bits{};
    for(int j=0;j<8;++j) bits[j]=cache(s.ink(x,y,f+j/16.),joint).labels;
    return bits;
}
double fieldCode(const Shot& s,const Jobs& q,const Field& b,Bill* bill=nullptr) {
    return resolve(s,q,Field32,bill,&b);
}
void classStudy(const Layout& joint);
void classes() {
    Layout joint(choose(),true);
    auto q=fresh(joint,bars,0,0,0);
    auto b=fields(joint,bars,0,0,0);
    for(int j=0;j<8;++j) {
        if(q[j].n!=16 || (j && b[j]==b[j-1])) throw runtime_error("invalid shifting witness");
    }
    Bill bill;
    double value=fieldCode(bars,q,b,&bill);
    cout<<"fixed n=16 fieldRuns="<<bill.runs<<" value="<<value<<" pool="<<resolve(bars,q,Pool)<<endl;
    if(bill.runs!=8) throw runtime_error("pooled unequal fields");
    classStudy(joint);
}

// Reference implementation for sparse store reads: select the ordinary
// four-lane mean iff the weights are uniform OR all four rays agree.
// In particular, this says nothing about the visibility of a later pose.
double laneCheck(const Shot& s,const Jobs& jobs,const Field& key) {
    double sum=0;
    for(int j=0,k;j<8;j=k) {
        k=j+1;
        while(k<8 && jobs[k].n==jobs[j].n && key[k]==key[j]) ++k;
        double light=0;
        for(int t=j;t<k;t++) {
            auto& r=jobs[t];
            if(r.d==0 || r.d==15 || r.b==0 || r.b==15) {
                light+=s.wall+(Shot::dark-s.wall)*popcount(r.d)/4.;
                continue;
            }
            double num=0,den=0;
            for(int i=0;i<4;i++) {
                double q=(r.b>>i)&1?1-s.opacity:1;
                num+=q*(((r.d>>i)&1)?Shot::dark:s.wall);
                den+=q;
            }
            light+=num/den;
        }
        sum+=(k-j)*closeRun(light/(k-j),s.opacity*jobs[j].n/64.)/8;
    }
    return 255*enc(sum);
}

// Stationary edge pixels only. Fourier components of the *error*, not
// of the moving scene itself, at 60 fps. These are not perceptual weights.
struct Spectrum {
    array<double,frames> values{};
    array<double,frames/2+1> energy{};
    I tracks=0;
    void add(int f,double v) {
        values[f]=v;
        if(f!=frames-1) return;
        ++tracks;
        double check=0;
        for(int k=0;k<=frames/2;k++) {
            double c=0,s=0;
            for(int j=0;j<frames;j++) {
                double theta=2*kPi*k*j/frames;
                c+=values[j]*cos(theta);
                s+=values[j]*sin(theta);
            }
            double e=(c*c+s*s)*(k==0 || k==frames/2?1:2)/(frames*frames);
            energy[k]+=e;
            check+=e;
        }
        double raw=inner_product(values.begin(),values.end(),values.begin(),0.)/frames;
        if(abs(check-raw)>1e-7) throw runtime_error("spectral mismatch");
    }
    void log(const char* name)const {
        double low=0,band=0,high=0;
        for(int k=1;k<=frames/2;k++) {
            double hz=60.*k/frames;
            (hz<6?low:hz<20?band:high)+=energy[k];
        }
        cout<<name<<" tracks="<<tracks<<" dc="<<sqrt(energy[0]/tracks)
            <<" low="<<sqrt(low/tracks)<<" band="<<sqrt(band/tracks)<<" high="<<sqrt(high/tracks)<<endl;
    }
};
void classTrial(const Shot& s,const Layout& stock,const Layout& joint) {
    cout<<"shot="<<s.name<<endl;
    Measure metrics[9];
    Spectrum spectrum[6];
    Bill bill[5]{};
    I different=0,hidden=0,changes=0,transitions=0,constantK=0;
    I mixed8=0,flat=0;
    double example=0,err=0;
    array<int,3> location{};
    for(int y=0;y<(s.bars?2:H);y++) for(int x=0;x<(s.bars?16:W);x++) {
        auto pack=cache(s.ink(x,y,0),joint);
        for(int f=0;f<frames;++f) {
            double area=s.ink(x,y,f+.25).area;
            bool edge=area>1e-8 && area<1-1e-8;
            if(!edge) {
                for(auto& row:metrics) row.add(f,false,0);
                continue;
            }
            auto q=fresh(joint,s,x,y,f,0,s.move?nullptr:&pack);
            Field b;
            if(!s.move) b.fill(pack.labels);
            else b=fields(joint,s,x,y,f);
            auto nom=fresh(stock,s,x,y,f);
            Jobs pinned=q;
            bool varies=false;
            for(int j=0;j<8;++j) {
                if(j) {
                    ++transitions;
                    different+=b[j]!=b[j-1] && q[j].n==q[j-1].n;
                    hidden+=b[j]!=b[j-1] && q[j].n==q[j-1].n && q[j].b==q[j-1].b;
                    changes+=q[j].n!=q[j-1].n;
                    varies|=popcount(q[j].b)!=popcount(q[0].b);
                }
                if(((b[j]>>(4*j))&15)!=q[j].b) throw runtime_error("inconsistent joint key");
                pinned[j].b=b[j]&15;
                pinned[j].d=0;
                for(int i=0;i<4;++i) {
                    auto p=joint.p.at(0,i);
                    if(s.blocked(x+p.x,y+p.y,f+j/16.)) pinned[j].d|=1u<<i;
                }
            }
            constantK+=!varies;
            if(!s.move && f==0) {
                mixed8+=pack.labels!=0 && pack.labels!=~0u;
                flat+=pack.labels==0 || pack.labels==~0u;
            }
            double ref=255*enc(reference(s,x,y,f));
            double current=resolve(s,q,Exact,&bill[0]);
            double full=fieldCode(s,q,b,&bill[1]);
            double count=resolve(s,q,Pool,&bill[2]);
            double fixed=resolve(s,nom,Exact,&bill[3]);
            double pin=resolve(s,pinned,Exact,&bill[4]);
            if(!s.move && count!=full) throw runtime_error("static field split");
            err=max(err,abs(full-laneCheck(s,q,b)));
            auto mid=fresh(joint,s,x,y,f,.5,s.move?nullptr:&pack);
            Field mb=b;
            if(s.move) for(int j=0;j<8;++j) mb[j]=cache(s.ink(x,y,f+(j+.5)/16.),joint).labels;
            double values[]={current,full,count,fixed,pin,fieldCode(s,mid,mb),
                             ref+count-full,ref+current-full,255*enc(reference(s,x,y,f,96))};
            for(int i=0;i<9;++i) metrics[i].add(f,true,values[i]-ref);
            if(!s.move || s.bars) for(int i=0;i<6;++i) spectrum[i].add(f,values[i]-ref);
            if(abs(full-count)>example){example=abs(full-count);location={x,y,f};}
        }
    }
    if(err>1e-8) throw runtime_error("incorrect sparse weighting");
    cout<<"transitions="<<transitions<<" changedN="<<changes<<" equalNNewField="<<different
        <<" activeMiss="<<hidden<<" constantKFrames="<<constantK<<" mixed32="<<mixed8<<" uniform32="<<flat
        <<" sparseDelta="<<err<<endl;
    cout<<"countVsField peak="<<example<<" xyf="<<location[0]<<","<<location[1]<<","<<location[2]<<endl;
    const char* names[]={"active","field","count","stock","pin","midField","countVsField","activeVsField","time"};
    for(int i=0;i<9;++i) {
        metrics[i].report(names[i]);
        if(i<6 && spectrum[i].tracks) spectrum[i].log(names[i]);
        if(i<5) cout<<"runs="<<bill[i].runs<<" views="<<bill[i].views<<" mixed="<<bill[i].mixed
                    <<" laneReads="<<bill[i].reads<<" fallback="<<bill[i].zero<<endl;
    }
}
void classStudy(const Layout& joint) {
    Layout stock(original,false);
    for(Shot s:{
        Shot{"slow",.101,0,1.35,1,1,0},
        Shot{"hdr",.61,.417,1.35,12,1,0},
        Shot{"fade",.61,.417,1.35,12,.75,0},
        Shot{"fast",2.18,-.75,2.7,12,1,0},
        Shot{"linked",.15625,0,1.35,12,1,.15625},
        Shot{"cross",-.61,.417,1.35,12,1,.15625},
        bars}) classTrial(s,stock,joint);
}
