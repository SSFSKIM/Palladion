#pragma once
namespace room::moments {
// Audit only. Repartition with the *reference* z envelope, measure
// disagreement by face rather than just total area or target colour.
struct Moment {
    double m=0;
    md::P sum{};
    bool hidden=false;
    void add(double mass,md::P center){m+=mass;sum=sum+center*mass;}
};
using Map=std::map<int,Moment>;
struct CenterAudit {
    md::Count clip;
    RayBill rays;
    LightBill shade,substitute;
    long accepted=0,drift=0,hidden=0,occluded=0,differentTag=0,probes=0;
    long wrongTarget=0,wrongColor=0;
    double hiddenMass=0,areaL1=0,firstL1=0,targetGap=0,wrongPeak=0;
    Pixel at{};
    int frame=-1,poseId=-1,owner=-1,blocker=-1;

    // A deliberately wrong alternative: reassign each mass to the
    // first hit through its conditional centroid. Bill every probe.
    bool inspect(const World& w,const Camera& c,Pixel p,int j,const Part& part,
                 V ray,const Light& value,Light& wrong){
        auto h=nearest(w,c,ray,rays);
        ++probes;
        bool covered=h.face!=part.face;
        differentTag+=covered!=part.hidden;
        if(!covered){wrong.add(value,part.mass);return false;}
        ++hidden;hiddenMass+=part.mass;
        Light other=radiance(w,c,h.face,ray,substitute);
        wrong.add(other,part.mass);
        wrongTarget+=other.target!=value.target;
        double loss=part.mass*std::max(peak(value.base-other.base),peak(value.edit-other.edit));
        wrongColor+=loss>1e-10;
        if(loss>wrongPeak){
            wrongPeak=loss;at=p;frame=int(c.frame);poseId=j;owner=part.face;blocker=h.face;
        }
        return true;
    }

    // Repeat the area reference's four child triangles on a hidden
    // face only. This isolates the lighting error of extending that
    // face to its centroid, separate from the geometry comparison.
    void high(const World& w,const Camera& c,Pixel p,const md::Piece& cell,Light& into){
        auto rule=[&](md::P a,md::P b,md::P d,double mass){
            auto g=(a+b+d)*(1./3);
            for(auto q:{a,b,d})
                into.add(radiance(w,c,cell.face,md::rayAt(c,p,(q+g)*.5),shade),mass/3);
        };
        const auto& r=cell.polygon;
        for(size_t i=2;i<r.size();++i){
            auto a=r[0],b=r[i-1],d=r[i];
            double mass=md::cross2(b-a,d-a)/8;
            if(mass<=0)continue;
            auto u=(a+b)*.5,v=(a+d)*.5,z=(b+d)*.5;
            rule(a,u,v,mass);rule(u,b,z,mass);rule(v,z,d,mass);rule(u,z,v,mass);
        }
    }

    void compare(const World& w,const Camera& c,Pixel p,const vector<md::Sheet>& bin,
                 const Parts& paid,const Light& candidate,const Light& area,
                 Light& referenceCenters,Light& refinedHidden){
        ++accepted;
        auto cells=md::square();
        for(auto& sheet:bin)md::insert(cells,sheet,clip);
        Map ref;
        for(auto& cell:cells){
            const auto& r=cell.polygon;
            for(size_t i=2;i<r.size();++i){
                auto a=r[0],b=r[i-1],d=r[i];
                double m=md::cross2(b-a,d-a)*.5;
                if(m>0)ref[cell.face].add(m,(a+b+d)*(1./3));
            }
        }
        for(auto& [face,r]:ref){
            auto pos=r.sum*(1/r.m);
            auto v=radiance(w,c,face,md::rayAt(c,p,pos),shade);
            referenceCenters.add(v,r.m);
            r.hidden=md::projected(bin,pos).face!=face;
            if(!r.hidden)refinedHidden.add(v,r.m);
            else ++occluded;
        }
        for(auto& cell:cells)if(ref.at(cell.face).hidden)high(w,c,p,cell,refinedHidden);

        for(auto& part:paid)ref[part.face].add(-part.mass,part.center);
        double a=0,m=0;
        for(auto& item:ref){
            auto& r=item.second;
            a+=std::abs(r.m);m+=std::abs(r.sum.x)+std::abs(r.sum.y);
        }
        drift+=a>1e-8||m>1e-8;
        areaL1=std::max(areaL1,a);firstL1=std::max(firstL1,m);
        targetGap=std::max(targetGap,std::abs(candidate.target-area.target));
        check(std::abs(referenceCenters.target-area.target)<1e-8&&
              std::abs(refinedHidden.target-area.target)<1e-8,"reference owner split changed support");
    }
    void print()const{
        cout<<"centroidAudit accepted="<<accepted<<" areaL1Peak="<<areaL1
            <<" firstL1Peak="<<firstL1<<" driftAbove1e-8="<<drift<<" targetPeak="<<targetGap
            <<" probes="<<probes<<" hidden="<<hidden<<" hiddenMass="<<hiddenMass
            <<" tagDisagreements="<<differentTag<<" refHidden="<<occluded
            <<" wrongTarget="<<wrongTarget<<" wrongScene="<<wrongColor
            <<" wrongScenePeak="<<wrongPeak<<"@"<<frame<<","<<poseId<<","<<at.first<<","<<at.second
            <<" faces="<<owner<<","<<blocker<<" extraClipTests="<<clip.tests<<'\n';
        rays.print("auditOnlyCenter");shade.print("auditOnlyOwner");substitute.print("auditOnlyWrong");
    }
};
} // namespace room::moments
