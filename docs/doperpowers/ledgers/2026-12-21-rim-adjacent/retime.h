#pragma once
// W-3d 320x180 f31/32. Discrete shutter keys, not interpolation
// instructions. Pose::origin is relative to the current eye in world axes.
namespace residual {
inline void retime(Camera& c,int variant,int j){
    curved::insist(variant>=0&&variant<=3&&j>=0&&j<8,"retime key");
    auto& ball=c.poses.at(4);
    curved::insist(ball.d->id==5&&ball.d->kind==Motion::Sphere,"wrong retime draw");
    if(variant==0)return;
    if(variant==3){
        // Entire radius-.3 ball beyond the right edge, still in the
        // depth slab: even (8-.3)/(8+.3) exceeds 160/focal.
        ball.origin=c.forward*8+c.right*8;
        return;
    }
    // Variant 1 keeps BOTH shutter endpoints bitwise stock. Variant 2
    // changes only the opening. Its new centre covers the vertical axis
    // from in front; key 6 looks through the same axis from behind.
    if(j==7||(j==0&&variant==1))return;
    if(j==0||j==6){
        ball.origin=(V{0,0,1.5}-c.eye)*(j==0?.75:1.125);
    }else if(j==1){
        // Near a trough of the actual wave, inside the sheet footprint.
        ball.origin=V{.5625,2.34375,.953125}-c.eye;
    }else if(j==2){
        // Outer equator of the rotating torus (draw 7).
        const auto& ring=c.poses.at(6);
        ball.origin=ring.origin+ring.rot.map({0,1.85,0});
    }else{
        // Same sightline as the centre of coplanar panes 12/13 at
        // each pose. Move in depth through both, not just across them.
        ball.origin=(V{2.6,1.6,1.4}-c.eye)*(.75+.25*(j-3));
    }
}
} // namespace residual
