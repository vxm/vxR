#include "FocusPick.h"
#include <algorithm>
#include <limits>

namespace studio {
namespace {
// Shear each projected triangle so the ray is the z axis. Shared edges
// evaluate with the same operands and opposite signs for either winding.
struct Projection {
    int x,y,z;
    double sx,sy,sz;
    explicit Projection(Vec direction) {
        const double d[]={direction.x,direction.y,direction.z};
        z=0;
        for (int i:{1,2}) if (std::abs(d[i])>std::abs(d[z])) z=i;
        x=(z+1)%3; y=(z+2)%3;
        sx=d[x]/d[z]; sy=d[y]/d[z]; sz=1/d[z];
    }
    Vec operator()(Vec p) const {
        const double v[]={p.x,p.y,p.z};
        return {v[x]-sx*v[z],v[y]-sy*v[z],sz*v[z]};
    }
};
}

std::optional<Vec> focusHit(const Camera &view,double u,double v,const Item &item) {
    if (!(u>=0 && u<1 && v>=0 && v<1 && view.tanX>0 && view.tanY>0)) return {};
    const auto right=view.right(), up=right.cross(view.forward);
    const Vec eye=view.eye(), ray=view.forward+right*((2*u-1)*view.tanX)+up*((2*v-1)*view.tanY);
    // Leave ray unnormalized. Its parameter is viewport axial depth, as
    // used by the OpenGL clipping planes, even at off-centre pixels.
    const double nearZ=std::max(.0001,view.distance*.0005);
    double depth=std::max(500.,view.distance*200);
    bool hit=false;
    auto accept=[&](double t) {
        if (t>=nearZ && t<depth) { depth=t; hit=true; }
    };
    const auto &m=item.model;
    if (item.type=="vxSphere" || item.type=="vxCylinder") {
        const bool cylinder=item.type=="vxCylinder";
        const double radius=m.axis(0).x, half=m.axis(1).y*.5;
        if (!(radius>0 && (!cylinder || half>0))) return {};
        const Vec o=eye-m.axis(3);
        Vec p=o,d=ray;
        if (cylinder) {
            p.y=d.y=0;
            if (ray.y!=0) for (double y:{-half,half}) {
                const double t=(y-o.y)/ray.y;
                const auto cap=p+d*t;
                if (cap.dot(cap)<=radius*radius) accept(t);
            }
        }
        const double a=d.dot(d);
        if (a>0) {
            const double mid=-p.dot(d)/a;
            const auto nearest=p+d*mid;
            const double r2=radius*radius-nearest.dot(nearest);
            if (r2>=0) {
                const double dt=std::sqrt(r2/a);
                for (double t:{mid-dt,mid+dt})
                    if (!cylinder || std::abs(o.y+t*ray.y)<=half) accept(t);
            }
        }
    } else {
        const Projection project(ray);
        const auto vertex=[&](SurfacePoint p) { return project(m.point({p[0],p[1],p[2]})-eye); };
        const auto face=[&](SurfacePoint i,SurfacePoint j,SurfacePoint k) {
            const auto a=vertex(i), b=vertex(j), c=vertex(k);
            const double x=b.x*c.y-c.x*b.y, y=c.x*a.y-a.x*c.y, z=a.x*b.y-b.x*a.y;
            if ((x<0 || y<0 || z<0) && (x>0 || y>0 || z>0)) return;
            const double det=x+y+z;
            if (det!=0) accept((x*a.z+y*b.z+z*c.z)/det);
        };
        if (item.type=="vxGeometry") visitPLY(item.path,face);
        else if (item.type=="vxHeightField") visitHeight(item.path,item.width,item.depth,item.scale,face);
        else if (item.type=="vxPlane") {
            face({-.5,0,-.5},{-.5,0,.5},{.5,0,.5});
            face({-.5,0,-.5},{.5,0,.5},{.5,0,-.5});
        }
        // A grid's preview box encloses an unknown occupancy. Its hull is
        // not evidence of a renderable surface at the chosen point.
    }
    if (!hit) return {};
    const auto point=eye+ray*depth;
    if (!std::isfinite(point.length())) return {};
    return point;
}
} // namespace studio
