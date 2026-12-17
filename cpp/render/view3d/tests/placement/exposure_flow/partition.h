#pragma once
// A transition width for this experiment, not an equality tolerance.
// Interpret the result as a cut probability, using ONE common uniform
// variate across all seven boundaries. No variate is sampled.
double strength(const Film& s,int k) {
    if(!k || k==8) return 1;
    double u=min(1.,16*distanceOf(s[k-1].ink,s[k].ink));
    return u*u*(3-2*u);
}
struct Block {
    Light z{};
    double mass=0;
    void add(const Pose& p) {
        double t=1-p.ink.a;
        plusEq(z,p.light,t);
        mass+=t;
    }
    void merge(const Block& b) {plusEq(z,b.z);mass+=b.mass;}
};
struct Price {
    int peak=0,words=0,spans=0;
};
// Compress starts to one bit per position; all boundary strengths can
// be reconstructed from Y5. Use integers explicitly here for clarity.
Result local(const Film& s,Price* cost=nullptr) {
    Result r;
    array<Block,8> stack{};
    array<int,8> start{};
    int top=0;
    Price p;
    for(int i=0;i<8;i++) {
        stack[top].add(s[i]);
        int end=i+1;
        double h=strength(s,end);
        if(h) {
            double low=0;
            for(;;) {
                int first=start[top];
                double left=strength(s,first),hi=min(left,h);
                if(hi>low) {
                    ++p.spans;
                    RGB b=view(stack[top].z,stack[top].mass,r.w);
                    for(int k=first,j;k<end;k=j) {
                        j=k+1;
                        while(j<end && s[j].ink==s[k].ink) ++j;
                        plusEq(r.out,over(s[k].ink,b,r.w),(hi-low)*(j-k)/8);
                    }
                }
                if(!top || h<left) break;
                low=left;
                stack[top-1].merge(stack[top]);
                --top;
            }
            if(h==1) top=0;
            else ++top;
            start[top]=end;
            stack[top]={};
        }
        if(end!=8) {
            // Completed hard cut doesn't have a live exposure.
            int live=top+(h==0);
            p.peak=max(p.peak,live);
            p.words+=4+8*live; // frame RGB and start mask, then live blocks
        }
    }
    if(cost) *cost=p;
    return r;
}
// Independent enumeration of threshold intervals and direct accumulation.
RGB sweep(const Film& s) {
    vector<double> cuts{0,1};
    for(int i=1;i<8;i++) cuts.push_back(strength(s,i));
    sort(cuts.begin(),cuts.end());
    RGB out{};
    Work w;
    for(int j=1;j<int(cuts.size());j++) {
        if(cuts[j-1]==cuts[j]) continue;
        double q=(cuts[j-1]+cuts[j])*.5;
        for(int l=0,h;l<8;l=h) {
            h=l+1;
            while(h<8 && strength(s,h)<=q) h++;
            Block pool;
            for(int k=l;k<h;k++) pool.add(s[k]);
            RGB b=view(pool.z,pool.mass,w);
            for(int k=l;k<h;k++) plusEq(out,over(s[k].ink,b,w),(cuts[j]-cuts[j-1])/8);
        }
    }
    return out;
}
// 48-byte directional approximation. At boundary p, emit fraction p
// of all surviving mass. Carry the remaining pooled light, not its view.
// Recover each ink's remaining share from the resident Y5 sequence.
Result prefix(const Film& s) {
    Result r;
    Block pool;
    for(int i=0;i<8;i++) {
        pool.add(s[i]);
        double p=strength(s,i+1);
        if(!p) continue;
        auto b=view(pool.z,pool.mass,r.w);
        double share=p;
        for(int k=i;k>=0 && share;k--) {
            plusEq(r.out,over(s[k].ink,b,r.w),share/8);
            share*=1-strength(s,k);
        }
        pool.mass*=1-p;
        for(auto& v:pool.z) v*=1-p;
    }
    return r;
}
