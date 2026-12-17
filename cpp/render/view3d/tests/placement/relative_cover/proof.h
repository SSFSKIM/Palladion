#pragma once

// Clip the displacement fraction [0,1] by linear inequalities.
// Spatial overlap needs strictly positive width, but depth ties can
// reveal the later rear draw, even at a single endpoint.
struct Interval {
    Q lo{0,1},hi{1,1};
    bool openL=false,openH=false;
    bool clip(int a,int b,Work& w,bool strict=true) {
        ++w.clips;
        if(!b) return strict?a>0:a>=0;
        Q cut{b>0?-a:a,abs(b)};
        if(b>0) {
            if(lo<cut) {lo=cut;openL=strict;}
            else if(!(cut<lo)) openL|=strict;
        } else {
            if(cut<hi) {hi=cut;openH=strict;}
            else if(!(hi<cut)) openH|=strict;
        }
        return lo<hi || (!(hi<lo) && !openL && !openH);
    }
};
bool reject(Block a,Plate p,Work& w,bool refine=true) {
    // Work in the carrier frame. All dimensions in this proof are
    // affine in the same fraction, including the relative depth rank.
    int x0=min(a.x,a.x+a.dx),x1=max(a.x,a.x+a.dx)+8;
    int y0=min(a.y,a.y+a.dy),y1=max(a.y,a.y+a.dy)+4;
    int z=max(a.z,a.z+a.dz);
    ++w.bound;
    if(x0<0 || x1>64 || y0<0 || y1>32 || z>=96) return false;
    // The whole right panel has greater depth than every survivor.
    // On the left, any simultaneously nearer or equal portion escapes.
    if(x0<32 && z>=64) {
        ++w.planes;
        Interval q;
        if(!refine || (q.clip(32-a.x,-a.dx,w) && q.clip(a.z-64,a.dz,w,false)))
            return false;
    }
    if(p.slit && x0*P<24*P+p.slit && x1>24 && y0<18 && y1>16) {
        ++w.planes;
        Interval q;
        if(!refine || (q.clip((24-a.x)*P+p.slit,-a.dx*P,w) && q.clip(a.x-16,a.dx,w)
            && q.clip(18-a.y,-a.dy,w) && q.clip(a.y-12,a.dy,w))) return false;
    }
    return true;
}
