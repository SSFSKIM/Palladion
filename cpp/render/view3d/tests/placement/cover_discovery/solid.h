#pragma once
// Only closed, consistently oriented opaque soups. Weld exact positions
// (including duplicated poles and seams), never a positional tolerance.
Solid discover(const Draw& d,Cold& bill) {
    if(d.m.opacity!=1) return {};
    auto b=d.boxes.front();
    V c=(b.lo+b.hi)*.5;
    double r=1e30;
    map<Key,int> weld;
    vector<int> id;
    for(auto v:d.verts) {
        ++bill.verts;
        Key k{v.p.x,v.p.y,v.p.z};
        id.push_back(weld.emplace(k,int(weld.size())).first->second);
    }
    map<pair<int,int>,unsigned> pairs;
    for(auto t:d.faces) {
        ++bill.planes;
        V a=d.verts[t[0]].p,p=d.verts[t[1]].p,q=d.verts[t[2]].p;
        V n=cross(p-a,q-a);
        if(dot2(n)<1e-24 || dot(n,a-c)<=1e-12) return {};
        r=min(r,dot(n,a-c)/length(n));
        for(int j=0;j<3;j++) {
            ++bill.edges;
            int x=id[t[j]],y=id[t[(j+1)%3]];
            unsigned bit=x<y?1:2;
            auto& mask=pairs[minmax(x,y)];
            if(x==y || (mask&bit)) return {};
            mask|=bit;
        }
    }
    bill.peak=max(bill.peak,I(id.size()*sizeof(int)+weld.size()*sizeof(pair<const Key,int>)
                            +pairs.size()*sizeof(pair<const pair<int,int>,unsigned>)));
    for(auto& entry:pairs) if(entry.second!=3) return {};
    return {d.id,c,r-1e-7};
}
