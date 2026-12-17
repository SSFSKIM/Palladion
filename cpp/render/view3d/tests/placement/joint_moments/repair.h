#pragma once
// A simple filled path is the signed sum of horizontal intervals
// extending right from each crossing. Restrict each interval to the
// supplied convex visible polygon. Keep its first moments with its area.
Joint repair(const Poly& p,const vector<Edge>& row,Pt origin,double opacity,Cost& c) {
    M full=moment(p,origin),ink{};
    if(full.a<=1e-14) {++c.empties;return {};}
    for(auto [a,b,s]:row) {
        ++c.edges;
        if(min(a.x,b.x)>=origin.x+1) continue;
        Poly q=clip(p,[&](Pt x){return x.y-a.y;},c);
        q=clip(q,[&](Pt x){return b.y-x.y;},c);
        if(max(a.x,b.x)>origin.x)
            q=clip(q,[&](Pt x){return cross(x-a,b-a);},c);
        ++c.wedges;
        ink=ink+moment(q,origin)*s;
    }
    return {full,full-ink*opacity};
}
