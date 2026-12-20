#pragma once
namespace curved {
inline void controls() {
    // A right-wall wrap and a disjoint two-edge cut distinguish area from
    // centroid and check both first-moment wall terms.
    auto test=[](std::vector<XY> path,double a,XY center) {
        Cells cells;
        XY p=path.back();
        for (auto q:path) {cells.split(p,q);p=q;}
        const Cell& c=cells.data.at({3,3});
        insist(std::abs(c.area()-a)<1e-12 && std::abs(c.mx()-a*center.x)<1e-12 &&
               std::abs(c.my()-a*center.y)<1e-12,"wrong cut moments");
    };
    test({{3.02,2.1},{5.1,2.1},{5.1,5.1},{3.02,5.1}},.98,{.51,.5});
    test({{2.1,3.1},{5.1,3.1},{5.1,3.7},{2.1,3.7}},.6,{.5,.4});
    test({{3.1,3.1},{3.7,3.1},{3.1,3.4}},.09,{.3,.2});
}
inline void flip(const Shape& mesh,const Eye& eye,int j,const std::set<std::pair<int,int>>& edges) {
    // Generator quad i=94, j=21. No poles or seam. Project both actual
    // narrowed triangles; the left meridian must leave and the right join.
    auto id=[](int i,int k){return 1+96*(k-1)+i;};
    int a=id(94,21),b=id(95,21),c=id(95,22),d=id(94,22);
    auto p=[&](int i){return eye.project(eye.centre+mesh.vertices.at(i));};
    auto present=[&](int i,int k){return edges.count({i,k}) || edges.count({k,i});};
    double t=det(p(b)-p(a),p(c)-p(a)),u=det(p(c)-p(a),p(d)-p(a));
    bool front=j<=2;
    insist((t<0)==front && (u<0)==front && present(a,d)==front && present(b,c)!=front,
           "did not recover the changing silhouette");
    if (j==2 || j==3)
        std::cout<<"switch j="<<j<<" det="<<t<<","<<u<<" left="<<present(a,d)
                 <<" right="<<present(b,c)<<"\n";
}
} // namespace curved
