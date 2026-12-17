#pragma once
// One witness per closed triangular sector. For this dyadic model
// corner signs are evaluated before any non-dyadic intersections.
IDs gate(const Tile& t,Count& cost) {
    array<Pt,4> corners{{{0,0},{8,0},{8,8},{0,8}}};
    array<array<Pt,3>,4> sectors;
    array<int,4> witness{-1,-1,-1,-1};
    for(int k=0;k<4;k++) {
        auto& tri=sectors[k];
        tri={corners[k],corners[(k+1)%4],Pt{4,4}};
        for(int i=0;i<int(t.faces.size());i++) {
            auto& a=t.faces[i];
            bool full=true;
            for(int e=0;e<3 && full;e++) for(auto v:tri) {
                ++cost.find;
                if(a.side(e,v)<0) {full=false;break;}
            }
            if(!full) continue;
            int& j=witness[k];
            if(j<0 || a.z({4,4})>=t.faces[j].z({4,4})) j=i;
        }
    }
    IDs out;
    for(int i=0;i<int(t.faces.size());i++) {
        bool hidden=true;
        for(int k=0;k<4 && hidden;k++) {
            int j=witness[k];
            if(j<0 || i==j) {hidden=false;break;}
            for(auto v:sectors[k]) {
                ++cost.reject;
                double d=t.faces[j].z(v)-t.faces[i].z(v);
                if(d<0 || (d==0 && j<i)) {hidden=false;break;}
            }
        }
        if(!hidden) out.push_back(i);
    }
    return out;
}
