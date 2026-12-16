// Project the triangle union to the ground from the lower-left emitter
// corner. Each non-cancelled incidence contributes a finite difference to
// a receiver row. The sum is the count of triangle layers, not coverage.
struct Anchor {
    array<int,S> jump{};
    long edges=0,rows=0,starts=0,visits=0,marks=0;
    void put(V a,V b,int sign) {
        ++edges;
        auto project=[](V v){return v+(v-corner)*(v.z/(H-v.z));};
        a=project(a);b=project(b);
        if(a.y==b.y)return;
        if(a.y>b.y){swap(a,b);sign=-sign;}
        // For a projected edge pointing up, winding falls as x increases.
        int start=max(0,int(ceil((a.y-origin.y)/dy)));
        int end=min(height,int(ceil((b.y-origin.y)/dy)));
        if(start<end)++rows;
        for(int y=start;y<end;y++){
            ++visits;
            double r=origin.y+y*dy;
            double x=a.x+(b.x-a.x)*((r-a.y)/(b.y-a.y));
            int i=max(0,int(ceil((x-origin.x)/dx)));
            if(i<width){++marks;jump[y*width+i]-=sign;}
        }
    }
    void finish(array<Profile,S>& out){
        for(int y=0;y<height;y++) {
            int n=0;
            for(int x=0;x<width;x++) {
                int j=y*width+x;
                n+=jump[j];
                assert(n>=0);
                out[j].root=n;
            }
        }
    }
};
