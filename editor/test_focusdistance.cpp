#include "FocusDistance.h"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace studio;
namespace fs=std::filesystem;
namespace {
void near(double actual, double expected) {
    if (!(std::abs(actual-expected)<1.e-12)) throw std::runtime_error("Unexpected camera focus");
}
template<class F>
void reject(F fn) {
    try { fn(); }
    catch(const std::invalid_argument &) { return; }
    throw std::runtime_error("Invalid focus accepted");
}
}

int main(int argc,char **argv) {
    const fs::path root=argc>1?argv[1]:"..";
    const auto dir=root/"scenes/brutalist";
    std::ifstream scene(dir/"court.vx");
    const auto doc=Document::parse({std::istreambuf_iterator<char>(scene),{}});
    const auto it=std::find_if(doc.nodes().begin(),doc.nodes().end(),
                              [](const Node &n){ return n.type=="vxCamera" && n.active(); });
    if (it==doc.nodes().end()) throw std::runtime_error("Missing Sun Court camera");
    const auto &sun=*it;
    // tools/brutalist.py sets the axial depth of this off-axis face point.
    near(focusDistance(sun,{-1.25,4.6,1.8},dir),14.425244761303732);
    near(focusDistance(sun,{-1.6026812313686625,3.6697503513887213,1.9396522104082372},dir),
         14.387600777980481);
    near(focusDistance(sun,{-1.2260586271272285,.21080651270318995,-3.8069549106286296},dir),
         9.0440751144496954);
    reject([&] { validateFocusDistance(sun,.03,dir); }); // outside the front, inside the focal length
    reject([&] { validateFocusDistance(sun,14,dir/"missing"); });
    auto modified=doc;
    const auto sunIndex=it-doc.nodes().begin();
    modified.set(sunIndex,"stopZMM","3.3"); // inside the second element
    reject([&] { validateFocusDistance(modified.nodes()[sunIndex],14,dir); });

    const double k=std::sqrt(.5);
    const Vec point{4*k,3,4*k};
    Node camera{"test","vxCamera",{}};
    near(focusDistance(camera,point),5); // Legacy radial focus.
    camera.fields.push_back({"thinLens","1"});
    near(focusDistance(camera,point),4);
    camera.fields.back().value="0";
    near(focusDistance(camera,point),5);
    camera.fields.push_back({"lensModel","\"triplet\""});
    near(focusDistance(camera,point),4);
    reject([&] { validateFocusDistance(camera,.1); });
    Node fileCamera{"file","vxCamera",{{"lensModel","\"spherical\""},{"lensFile","\"triplet.lens\""}}};
    const double scale=focusImageScale(camera,4,dir);
    near(scale,focusImageScale(fileCamera,4,root/"data/lenses"));
    if (!(scale>44.56)) throw std::runtime_error("Expected finite-conjugate image scale");

    Matrix pose;
    pose.set(0,{1.1,.1,.1});
    pose.set(1,{0,.2,.3});
    pose.set(2,{0,0,2});
    pose.set(3,{10,-3,12});
    camera.fields.push_back({"transform",pose.str()});
    near(focusDistance(camera,pose.point(point)),4);
    reject([&] { focusDistance(camera,pose.point(point*(-1))); });
    reject([&] { focusDistance(camera,pose.axis(3)); });
    reject([&] { focusDistance(camera,{0,std::numeric_limits<double>::quiet_NaN(),0}); });
    reject([&] { validateFocusDistance(camera,std::numeric_limits<double>::infinity()); });
    pose.set(1,pose.axis(0));
    camera.fields.back().value=pose.str();
    reject([&] { focusDistance(camera,point); });
    camera.fields.back().value="[1 2 3]";
    reject([&] { focusDistance(camera,point); });
    camera.fields.pop_back();
    camera.fields.push_back({"lensModel","\"triplet\""});
    reject([&] { focusDistance(camera,point); });
    camera.fields.pop_back();
    camera.fields.back().value="\"unknown\"";
    reject([&] { focusDistance(camera,point); });

    std::cout<<"Sun Court, legacy radial, thin, physical focus and invalid targets passed\n";
}
