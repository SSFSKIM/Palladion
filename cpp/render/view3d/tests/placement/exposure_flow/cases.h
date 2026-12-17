#pragma once
enum class Case {Clear,Text,Seam,Swapped,Hard,Edge,Fade,Pulse,Colour,Blackout};
Film make(Case kind,int f=0) {
    Film a;
    for(int j=0;j<8;j++) {
        double t=f+j/8.;
        auto saw=[](double t){
            return 1-abs(2*(t-floor(t))-1);
        };
        double v=saw(t/4+.02);
        double mask=saw(t/7+.41);
        double ink=kind==Case::Colour?(j<4?0:1):.75;
        Ink h=uniformInk(.5,ink);
        double bright=j<4?0:12;
        array<Light,4> lanes;
        constexpr double x[]={.375,.875,.125,.625};
        for(int k=0;k<4;k++) {
            // A moving scene occluder reveals a bright wall (including
            // nontrivial O and W on the occluder). The Screen text has
            // exact unit-pixel area and point alpha on the same lanes.
            bool wall=x[k]>=v;
            lanes[k]=wall?scene(12):scene(.015625,.625,.125);
        }
        switch(kind) {
        case Case::Clear: h={}; break;
        case Case::Text:
            for(int k=0;k<4;k++) h.b[k]=x[k]<.5;
            break;
        case Case::Seam: return seam(0x1p-15,12);
        case Case::Swapped:
            for(int k=0;k<4;k++) {
                h.b[k]=(x[k]<.5)==(j<4);
                lanes[k]=scene(x[k]<.5?12:.015625);
            }
            break;
        case Case::Hard:
            h=uniformInk(j<4?0:1,0);
            lanes.fill(scene(bright));
            break;
        case Case::Edge:
            h=uniformInk(mask,1);
            for(int k=0;k<4;k++) h.b[k]=x[k]<mask;
            break;
        case Case::Fade: h=uniformInk(mask,.3);break;
        case Case::Pulse:
            h=uniformInk(.875*(j>=4),0);
            lanes.fill(scene(bright));
            break;
        case Case::Colour:
            if(f) h=uniformInk(.5,1-ink);
            lanes.fill(scene(bright));
            break;
        case Case::Blackout:
            h=uniformInk(j==4?1:0,0);
            lanes.fill(scene((j%2)*12));
            break;
        }
        a[j]={h,condition(h,lanes)};
    }
    return a;
}
