#include "FocusPick.h"
#include "FocusDistance.h"
#include <chrono>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>

using namespace studio;
namespace fs=std::filesystem;
namespace {
void check(bool ok,const char *what) {
    if (!ok) throw std::runtime_error(what);
}

void primitives() {
    Camera view;
    Item obj{};
    obj.type="vxSphere";
    const auto side=focusHit(view,.55,.5,obj);
    check(side && side->x<0 && side->z<0 && std::abs(side->length()-1)<1e-13,
          "Sphere should use the near analytic surface");
    check(!focusHit(view,.9,.5,obj) && !focusHit(view,.5,-.1,obj),"Miss or outside gate");
    obj.type="vxCylinder";
    const auto rim=focusHit(view,.55,.5,obj);
    check(rim && (*rim-*side).length()<1e-13 && !focusHit(view,.55,.95,obj),
          "Finite cylinder side or height");
    view.forward={0,-1,0}; view.up={0,0,1};
    const auto cap=focusHit(view,.5,.5,obj);
    check(cap && cap->y==.5,"Cylinder cap");
    obj.type="vxPlane";
    const auto floor=focusHit(view,.5,.5,obj);
    check(floor && floor->length()==0,"Plane shared edge");
    obj.type="vxGrid";
    check(!focusHit(view,.5,.5,obj),"A proxy box cannot establish a focus target");
}

void instances() {
    const auto dir=fs::temp_directory_path()/
        ("vxr-focus-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    check(fs::create_directory(dir),"Temporary folder");
    const auto file=dir/"pair.ply";
    // Reversed winding, a mirrored/sheared placement, shared diagonal, an
    // occluded face and a decimal coordinate not representable as float.
    std::ofstream(file)<<
        "ply\nformat ascii 1.0\nelement vertex 7\nproperty double x\nproperty double y\n"
        "property double z\nelement face 2\nproperty list uchar uint vertex_indices\nend_header\n"
        "-1 -1 2\n1 -1 2\n0 1 2\n"
        "-1 -1 0.123456789\n1 -1 0.123456789\n1 1 0.123456789\n-1 1 0.123456789\n"
        "3 0 1 2\n4 6 5 4 3\n";
    const auto doc=Document::parse(R"(#vxR scene
#format ascii 1.0

node
{
name = "source"
type = "vxGeometry"
prototype = 1
filePath = "pair.ply"
}
node
{
name = "placement"
type = "vxInstance"
source = "source"
transform = [-2 0 0 0 0.5 2 0 0 0 0 3 0 0 0 1 1]
}
)");
    const auto scene=items(doc,dir);
    check(scene.size()==1 && scene.front().node==1,"Expected only the visible instance");
    auto hit=focusHit(Camera{},.5,.5,scene.front());
    check(hit && std::abs(hit->z-1.370370367)<1e-13,"Lost binary64 position or near surface");
    auto clipped=scene.front();
    clipped.model.set(3,{0,0,-8-3*.123456789+.0001});
    hit=focusHit(Camera{},.5,.5,clipped);
    check(hit && std::abs(hit->z-(-8-3*.123456789+.0001+6))<1e-13,"Viewport near clip");
    fs::remove(file); fs::remove(dir);
    try { focusHit(Camera{},.5,.5,clipped); }
    catch (const std::runtime_error &) { return; }
    throw std::runtime_error("Missing mesh should be reported");
}

void sunCourt(const fs::path &root) {
    const auto dir=root/"scenes/brutalist";
    std::ifstream f(dir/"court.vx");
    check(bool(f),"Missing Sun Court");
    auto doc=Document::parse({std::istreambuf_iterator<char>(f),{}});
    const Node *camera=nullptr;
    for (auto &n:doc.nodes()) if (n.type=="vxCamera" && n.active()) camera=&n;
    check(camera,"Missing camera");
    const auto view=Camera::from(*camera,dir);
    const auto scene=items(doc,dir);
    // Stand in for the ID buffer by finding the nearest visible placement.
    // Test pixel coordinates are zero-based from top left at 640x360.
    auto pick=[&](int x,int y,const char *name,Vec expected) {
        double depth=1e9;
        Vec p;
        std::string object;
        for (const auto &item:scene) {
            auto hit=focusHit(view,(x+.5)/640,(359.5-y)/360,item);
            if (!hit) continue;
            const double z=(*hit-view.eye()).dot(view.forward);
            if (z<depth) { depth=z; p=*hit; object=doc.nodes()[item.node].name; }
        }
        std::cout<<std::setprecision(17)<<"Sun Court ("<<x<<","<<y<<") "<<object
                 <<" at "<<p.x<<" "<<p.y<<" "<<p.z<<", axial depth "<<depth<<'\n';
        check(object==name && (p-expected).length()<1e-9,"Wrong visible Sun Court surface");
        check(std::abs(focusDistance(*camera,p,dir)-depth)<1e-11,"Wrong Sun Court focus distance");
    };
    pick(415,144,"venus",{-1.5914952161203351,3.6564783599185584,1.9310110188275882});
    pick(320,323,"sand",{-1.2152070343812134,.2081449879726971,-3.757418204942871});
    pick(320,165,"stair",{4.9911940172806215,3.904200994609231,12.00020099460923});
}
}

int main(int argc,char **argv) {
    primitives();
    instances();
    sunCourt(argc>1?argv[1]:"..");
}
