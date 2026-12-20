#pragma once
// NovaZeeke, Japanese Classroom (CC BY 3.0) via Benedikt Bitterli.
// Previous complete CPU runs: e89882c5e clocks.counts, 8b610dcdb holdouts.counts.
namespace room::space {
struct Pin {
    int f,sites,target;
    double base,coral,effect,peakEdit,spaceEdit,timeEdit;
    long rounded16;
    void verify(const motion_detail::Errors& total,const motion_detail::Errors& spatial,
                const motion_detail::Errors& time,long n,long changed)const{
        auto near=[](double a,double b){return std::abs(a-b)<1e-5;};
        check(n==target&&near(total.base.sse,base)&&near(total.edit.sse,coral)&&
              near(total.effect.sse,effect)&&near(total.effect.hi,peakEdit)&&
              near(spatial.effect.sse,spaceEdit)&&near(time.effect.sse,timeEdit)&&
              changed==rounded16,"fixed R15 replay changed");
    }
};
inline Pin prior(int f){
    constexpr Pin pins[]={
        {58,938,28,27.5476684931762,102.854402604393,87.5435380528907,3.38060151363797,
         67.4123392443625,13.0528260430914,0},
        {59,905,276,267.882077858995,1021.0981293659,870.79523886592,7.56597811422201,
         723.259288934193,114.537463220517,7},
        {65,979,771,239.657637353016,5607.8245564083,4974.61133349072,15.8133434912516,
         4943.93853570637,22.2843918747153,368},
        {77,1031,817,2499.06616270829,5869.33066500794,4489.6687965059,9.85444588574157,
         4579.11133137655,20.9057951362961,540},
        {89,1144,960,1513.55742507198,5254.10482528657,4413.81508793846,10.6486663359128,
         4489.55794217096,18.4663429085591,550}
    };
    for(auto row:pins)if(f==row.f)return row;
    throw std::invalid_argument("expected pair starting 58, 59, 65, 77 or 89");
}

// Test actual dyadic cell occupancy, not the bit formula generating it.
// Ranks are unsnapped coordinates; pose rank uses j, not 2j/15.
template<class Table> constexpr bool net(const Table& table){
    for(int t=0;t<=3;++t)for(int x=0;x<=5-t;++x){
        int y=5-t-x;
        bool taken[32]{};
        for(int j=0;j<8;++j)for(auto p:table[j]){
            if(!(p.x>0&&p.x<1&&p.y>0&&p.y<1))return false;
            int cell=((j>>(3-t))<<(x+y))+(int(p.x*(1<<x))<<y)+int(p.y*(1<<y));
            if(taken[cell])return false;
            taken[cell]=true;
        }
    }
    return true;
}
template<class Table> constexpr bool legal(const Table& table){
    for(int j=0;j<8;++j){
        double x=0,y=0;
        bool rows[4]{},cols[4]{},quadrants[4]{};
        for(int s=0;s<4;++s){
            auto p=table[j][s];
            if(!(p.x>0&&p.x<1&&p.y>0&&p.y<1))return false;
            if(!j&&(p.x!=motion_detail::lanes[s].x||p.y!=motion_detail::lanes[s].y))return false;
            int a=int(p.x*4),b=int(p.y*4),q=(a/2)*2+b/2;
            if(rows[b]||cols[a]||quadrants[q])return false;
            rows[b]=cols[a]=quadrants[q]=true;
            x+=p.x;y+=p.y;
        }
        if(x!=2||y!=2)return false;
    }
    return true;
}
} // namespace room::space
