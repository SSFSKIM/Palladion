#pragma once

// All inputs here are nonnegative. Sum floor((a*i+b)/m), i=0..n-1.
// Remove whole rows, then transpose the remainder. Counts and products
// fit int64 for this frame length and the admitted single binade.
I floors(I n,I a,I b,I m,Work& w) {
    I sum=0;
    for(;;) {
        ++w.steps;
        sum+=(n*(n-1)/2)*(a/m)+n*(b/m);
        a%=m;
        b%=m;
        I y=a*n+b;
        if(y<m) return sum;
        n=y/m;
        b=y%m;
        swap(a,m);
    }
}
// Number of exact matches to residue r modulo two ulps.
I residue(I n,I a,I b,I r,Work& w) {
    I z=b+2*Q-r;
    return floors(n,a,z,2*Q,w)-floors(n,a,z-1,2*Q,w);
}
I rounded(Line f,I l,I r,Work& w) {
    ++w.rounds;
    I n=r-l,a=abs(f.slope),b=min(f.at(l),f.at(r-1));
    // Correct half-up at every even-lower halfway point.
    return floors(n,a,b+Q/2,Q,w)-residue(n,a,b,Q/2,w);
}
// g dominates f in unrounded depth throughout [l,r). Count ties in
// stored depth. Beyond a one-ulp gap they are impossible.
I ties(Line g,Line f,I l,I r,Work& w) {
    auto gap=[&](I t){return g.at(t)-f.at(t);};
    I a=gap(l),b=gap(r-1),v=g.slope-f.slope;
    if(min(a,b)>Q) return 0;
    if(a>Q) l+=(a-Q-v-1)/(-v);
    if(b>Q) r-=(b-Q+v-1)/v;
    ++w.near;
    // The rounded gap is now zero or one, except when an interval
    // exactly one ulp wide straddles an odd integer at both half ties.
    I two=0;
    if(v==0 && a==Q)
        two=residue(r-l,abs(f.slope),min(f.at(l),f.at(r-1)),Q/2,w);
    if(v!=0) {
        I t=v>0?r-1:l;
        two=gap(t)==Q && f.at(t)%(2*Q)==Q/2;
    }
    return r-l-rounded(g,l,r,w)+rounded(f,l,r,w)+two;
}
struct Query {
    const Scene& s;
    Work& w;
    I budget;
    Counts mass;
    bool visit(size_t n) {
        if(w.visits+I(n)>budget) return false;
        w.visits+=n;
        return true;
    }
    bool collect(const vector<int>& ids,I l,I r,int level) {
        ++w.spans;
        w.depth=max(w.depth,level);
        if(!visit(ids.size())) return false;
        int pivot=ids.front();
        I mid=(l+r-1)/2;
        for(int i:ids) if(s[i].at(mid)>=s[pivot].at(mid)) pivot=i;

        vector<int> kept;
        if(!visit(ids.size())) return false;
        bool split=false;
        for(int i:ids) {
            I a=s[pivot].at(l)-s[i].at(l),b=s[pivot].at(r-1)-s[i].at(r-1);
            // Earlier can never beat a later no-farther draw. Later
            // requires STRICTLY more than an ulp of separation to drop.
            if(i!=pivot && min(a,b)>(i<pivot?-1:Q)) continue;
            kept.push_back(i);
            split|=min(a,b)<0;
        }
        // With a known real envelope, seek a single real maximizer
        // per suffix. Split on uncertainty before publishing any counts.
        vector<int> suffix;
        if(!split) {
            if(!visit(kept.size())) return false;
            for(auto it=kept.rbegin();it!=kept.rend();++it) {
                int i=*it;
                if(!suffix.empty()) {
                    int j=suffix.back();
                    I a=s[i].at(l)-s[j].at(l),b=s[i].at(r-1)-s[j].at(r-1);
                    if(max(a,b)<=0) continue;
                    if(min(a,b)<0) {split=true;break;}
                }
                suffix.push_back(i);
            }
        }
        if(split) {
            I m=(l+r)/2;
            return collect(kept,l,m,level+1) && collect(kept,m,r,level+1);
        }
        I previous=0;
        for(int i:suffix) {
            I count=i==pivot?r-l:ties(s[pivot],s[i],l,r,w);
            require(count>=previous && count<=r-l,"invalid cumulative count");
            mass[i]+=count-previous;
            previous=count;
        }
        require(previous==r-l,"missing suffix");
        return true;
    }
};
Counts solve(const Scene& s,Work& w,I n=T,I budget=16384) {
    require(!s.empty() && n>=1 && n<=T,"domain");
    w={};
    for(auto f:s) {
        require(f.slope>=-Q/4 && f.slope<=Q/4 && f.start>=0 && f.start<2*base,"ramp range");
        for(I t:{I(0),n-1})
            require(f.at(t)>=I(1<<23)*Q && f.at(t)<I(1<<24)*Q,"binade");
    }
    vector<int> ids(s.size());
    iota(ids.begin(),ids.end(),0);
    Query q{s,w,budget,Counts(s.size())};
    if(!q.collect(ids,0,n,0)) {
        w.refused=true;
        return {};
    }
    return q.mass;
}
