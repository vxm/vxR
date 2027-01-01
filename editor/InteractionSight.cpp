#include "InteractionSight.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace studio {

InteractionSight interactionSight(const InteractionStage &stage, int listener) {
    const auto &a=stage.seats.at(listener), &b=stage.seats.at(stage.speaker);
    const double dx=b.x-a.x, dz=b.z-a.z, d=std::hypot(dx,dz), r=stageHeadRadius;
    if (!(d>2*r)) throw std::invalid_argument("Choose distinct, separated seats.");
    const double fx=dx/d, fz=dz/d, slope=r/std::sqrt(d*d-r*r);
    InteractionSight result;
    auto cast=[&](double u,double v) {
        const double length=std::sqrt(1+u*u+v*v);
        const double x=(fx-fz*u)/length, y=v/length, z=(fz+fx*u)/length;
        double near=0, far=d+r;
        auto slab=[&](double p,double dir,double low,double high) {
            if (dir==0) return p>=low && p<=high;
            const double t0=(low-p)/dir, t1=(high-p)/dir;
            near=std::max(near,std::min(t0,t1));
            far=std::min(far,std::max(t0,t1));
            return near<=far;
        };
        int hit=stage.speaker;
        double closest=d+r;
        if (stage.dividerCm &&
            slab(a.x,x,-stageScreenHalfWidth,stageScreenHalfWidth) &&
            slab(stageEyeY,y,stageScreenBottom,stage.dividerTop()) &&
            slab(a.z,z,-stageScreenHalfDepth,stageScreenHalfDepth)) {
            closest=near;
            hit=SightRay::divider;
        }
        for (int k=0;k<int(stage.seats.size());++k) {
            if (k==listener) continue;
            const auto &seat=stage.seats[k];
            const double sx=seat.x-a.x, sz=seat.z-a.z;
            const double t=sx*x+sz*z;
            if (t<=0) continue;
            const double px=sx-t*x, pz=sz-t*z;
            const double disc=r*r-px*px-pz*pz-t*t*y*y;
            if (disc<0) continue;
            const double first=t-std::sqrt(disc);
            if (first>=0 && first<closest) {
                closest=first;
                hit=k;
            }
        }
        return SightRay{a.x+closest*x,a.z+closest*z,closest,hit};
    };
    // Sample symmetric cell centres on the projected disk. Counting the
    // diagram's equator would bias the result at an eye-height edge.
    constexpr int n=64;
    for (int j=1-n;j<n;j+=2) for (int i=1-n;i<n;i+=2) {
        if (i*i+j*j>=n*n) continue;
        ++result.samples;
        if (cast(i*slope/n,j*slope/n).hit==stage.speaker) ++result.visible;
    }
    for (int i=-10;i<=10;++i) result.equator.push_back(cast(i*slope/10.5,0));
    return result;
}

} // namespace studio
