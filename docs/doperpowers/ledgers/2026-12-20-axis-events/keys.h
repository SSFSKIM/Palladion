#pragma once
// Audit only, after joint::compare. A key is (frame, pixel, lit region),
// not a lane hit. Side and end share the already billed dark term.
// No M192 information reaches plan or the j4 centre shades.
namespace keys {
using barlight::check;

inline void checkTail(const joint::Entry& r){
    // 4bdc80606 priorTail: budget reverts BOTH masses, so its error is
    // not a measurement of the floor term alone. Rescue holds the tail.
    check(r.legacy && !r.bad && r.refused && r.base.top>joint::eps &&
          r.base.ground<=joint::eps && std::abs(r.lit.ground-.002783872833)<1e-8 &&
          std::abs(r.goal.ground-.002807493478)<1e-8,"missing tail floor control");
    auto error=[&](joint::Arm a){return peak(r.rgb[a]-r.truth);};
    check(std::abs(error(joint::Budget)-5.422496057)<1e-6 &&
          std::abs(error(joint::Rescue)-.8347445095)<1e-6 &&
          std::abs(error(joint::Lit)-.06575582582)<1e-6,"paid tail RGB changed");
    std::cout<<"keyControl f52 678,1011 floorR15="<<r.base.ground
             <<" floorPaid="<<r.lit.ground<<" floorM192="<<r.goal.ground
             <<" budget="<<error(joint::Budget)<<" rescue="<<error(joint::Rescue)
             <<" paid="<<error(joint::Lit)<<'\n';
}

struct Region {
    long baseCalls=0,extraCalls=0,unusedBase=0,extraWithoutGoal=0;
    long absent=0,stillAbsent=0,dropped=0;
    double absentMass=0,stillMass=0,droppedMass=0;
    void add(double base,double lit,double goal){
        const bool had=base>joint::eps,used=lit>joint::eps,want=goal>joint::eps;
        baseCalls+=had;
        extraCalls+=!had && used;
        unusedBase+=had && !used;
        extraWithoutGoal+=!had && used && !want;
        if(!want)return;
        if(!had){
            ++absent;absentMass+=goal;
            if(!used){++stillAbsent;stillMass+=goal;}
        }else if(!used){
            ++dropped;droppedMass+=goal;
        }
    }
    void print(const char* name)const{
        std::cout<<"keyRegion "<<name<<" anchor="<<baseCalls<<" extra="<<extraCalls
                 <<" unusedAnchor="<<unusedBase<<" extraWithoutM192="<<extraWithoutGoal
                 <<" absentR15="<<absent<<":"<<absentMass
                 <<" stillAbsent="<<stillAbsent<<":"<<stillMass
                 <<" dropped="<<dropped<<":"<<droppedMass<<'\n';
    }
};

struct Cohort {
    Region top,floor;
    long sites=0,refused=0,invalid=0,unrepresented=0,byteOver1=0;
    joint::Witness worst;
    void add(int f,axis::Pixel p,const joint::Entry& r){
        ++sites;refused+=r.refused;invalid+=r.bad;
        top.add(r.base.top,r.lit.top,r.goal.top);
        floor.add(r.base.ground,r.lit.ground,r.goal.ground);
        if((r.goal.top>joint::eps && r.lit.top<=joint::eps) ||
           (r.goal.ground>joint::eps && r.lit.ground<=joint::eps)){
            ++unrepresented;
            byteOver1+=barlight::bytePeak(r.rgb[joint::Lit],r.truth)>1;
            worst.take(peak(r.rgb[joint::Lit]-r.truth),f,p,r);
        }
    }
    void print(int width,const char* label)const{
        std::cout<<"keys width="<<width<<" cohort="<<label<<" sites="<<sites
                 <<" budgetRefused="<<refused<<" invalid="<<invalid
                 <<" unrepresentedSites="<<unrepresented<<" ofThoseByteOver1="<<byteOver1<<'\n';
        top.print("top");floor.print("floor");
        worst.print("worstUnrepresented");
    }
};

struct Bill {
    long anchor=0,newTop=0,newGround=0;
    Cohort original,added;
    int tail=0;
    void add(int f,axis::Pixel p,const joint::Entry& r){
        check(r.active,"inactive light bill");
        (r.legacy?original:added).add(f,p,r);
        anchor=original.top.baseCalls+original.floor.baseCalls+added.top.baseCalls+added.floor.baseCalls;
        newTop=original.top.extraCalls+added.top.extraCalls;
        newGround=original.floor.extraCalls+added.floor.extraCalls;
        if(f==52 && p==axis::Pixel{678,1011}){++tail;checkTail(r);}
    }
    void print(int width)const{
        // 6243e79d4 refined-time, excluding three shared dark shades,
        // fixed rays, reference quadrature and two oracle shades per site.
        const bool small=width==320;
        check(tail==(small?0:1),"tail control count");
        check(original.sites==(small?845:19492) &&
              original.top.baseCalls+original.floor.baseCalls==(small?1476:26262) &&
              original.top.extraCalls==0 && original.floor.extraCalls==(small?6:215) &&
              original.refused==(small?0:81) && !original.invalid,"original key bill drift");
        original.print(width,"refined");added.print(width,"added");
    }
};
} // namespace keys
