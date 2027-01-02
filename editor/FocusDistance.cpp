#include "FocusDistance.h"
#include "../headers/AnamorphicDesign.h"
#include "../headers/AnamorphicFocus.h"
#include <algorithm>
#include <fstream>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace studio {
namespace {
using Path = std::filesystem::path;

std::string field(const Node &node, const char *key) {
    const Field *found=nullptr;
    for (const auto &f:node.fields) if (f.key==key) {
        if (found) throw std::invalid_argument(std::string("Duplicate camera attribute ")+key);
        found=&f;
    }
    return found?found->value:"";
}

double scalar(const Node &node, const char *key, double fallback) {
    const auto text=field(node,key);
    if (text.empty()) return fallback;
    std::istringstream stream(text);
    stream.imbue(std::locale::classic());
    double x;
    if (!(stream>>x) || !(stream>>std::ws).eof() || !std::isfinite(x))
        throw std::invalid_argument(std::string("Expected a finite number for ")+key);
    return x;
}

// Invert the affine camera-to-world map. A normalized world-space dot
// product alone would silently change the focus on a scaled camera.
Vec cameraSpace(const Node &node, Vec world) {
    Matrix pose;
    const auto text=field(node,"transform");
    if (!text.empty()) {
        std::istringstream stream(text);
        stream.imbue(std::locale::classic());
        char start,end;
        stream>>start;
        for (auto &x:pose.m) stream>>x;
        if (!(stream>>end) || start!='[' || end!=']' || !(stream>>std::ws).eof() ||
            pose.m[3]!=0 || pose.m[7]!=0 || pose.m[11]!=0 || pose.m[15]!=1)
            throw std::invalid_argument("Expected an affine camera transform.");
    }
    const auto x=pose.axis(0), y=pose.axis(1), z=pose.axis(2), p=world-pose.axis(3);
    const auto det=x.dot(y.cross(z));
    if (!std::isfinite(det) || !(std::abs(det)>32*std::numeric_limits<double>::epsilon()*
            x.length()*y.length()*z.length()))
        throw std::invalid_argument("Cannot focus with a singular camera transform.");
    return {p.dot(y.cross(z))/det,p.dot(z.cross(x))/det,p.dot(x.cross(y))/det};
}

struct Surface {
    double z,radius,index,diameter;
    double curvature() const { return radius==0?0:1/radius; }
    double sag(double r) const {
        const auto t=curvature()*r;
        return t*r/(1+std::sqrt(1-t*t));
    }
};

// Mirror the paraxial refocus and iris geometry in TripletLens.cpp. The
// viewport needs no ray tracer, pupil sampling or wavelength integration.
FocusScales physicalScales(const Node &node, double distance, const Path &dir) {
    const auto model=field(node,"lensModel"), file=field(node,"lensFile");
    const bool anamorphic=model=="\"anamorphic\"";
    if (!anamorphic && !field(node,"anamorphicScale").empty())
        throw std::invalid_argument("anamorphicScale requires the anamorphic lens.");
    const auto scale=scalar(node,"anamorphicScale",1);
    const double focus=distance*scalar(node,"lensMmPerUnit",85);
    const double stop=scalar(node,"stopZMM",0), diameter=scalar(node,"stopDiameterMM",3);
    const auto sampling=field(node,"pupilSampling");
    if (!(focus>0 && std::isfinite(focus) && diameter>0))
        throw std::invalid_argument("Check the camera focus, scene scale and stop diameter.");
    if (sampling=="\"full\"" && stop==0)
        throw std::invalid_argument("Full pupil sampling requires an internal stop.");
    struct HorizontalSurface { double z,index,curvature; };
    std::vector<HorizontalSurface> horizontal;
    double a=1,b=0,c=0,d=1;
    Surface prev{0,0,1,0};
    unsigned count=0;
    bool iris=stop==0;
    auto add=[&](Surface s,bool cylinder=false) {
        const double edge=s.sag(s.diameter/2);
        if (count==0) {
            if (s.z+edge<0 || (stop==0 && diameter>s.diameter))
                throw std::invalid_argument("Rear stop does not fit the lens.");
        } else {
            const auto r=std::min(s.diameter,prev.diameter)/2;
            if (!(s.z>prev.z && s.z+s.sag(r)>prev.z+prev.sag(r)))
                throw std::invalid_argument("Lens surfaces touch or intersect.");
            if (prev.index==1 && prev.z+std::max(0.,prev.sag(prev.diameter/2))<stop &&
                stop<s.z+std::min(0.,edge)) iris=true;
        }
        const auto step=(s.z-prev.z)/prev.index;
        a+=step*c;
        b+=step*d;
        // The vertical meridian sees the cylindrical groups as plane slabs.
        const auto power=cylinder?0:(s.index-prev.index)*s.curvature();
        c-=power*a;
        d-=power*b;
        if (anamorphic) horizontal.push_back({s.z,s.index,s.curvature()});
        ++count;
        prev=s;
    };
    if (model=="\"triplet\"") {
        if (!file.empty()) throw std::invalid_argument("Only a spherical camera takes a lensFile.");
        // Built-in prescription from TripletLens::readSurfaces.
        for (auto s:std::initializer_list<Surface>{{0,14.02,1.55,15.6},{3,368.45,1,15.6},
            {5,-34.56,1.79,15.6},{6.3,20.57,1,15.6},{8.3,80.39,1.60,15.6},{11.3,-17.74,1,15.6}})
            add(s);
    } else if (anamorphic) {
        if (!(scale>0)) throw std::invalid_argument("Anamorphic scale must be positive.");
        if (!file.empty() || stop!=0 || !sampling.empty())
            throw std::invalid_argument("Anamorphic cameras use a built-in prescription and fixed rear stop.");
        if (!field(node,"splitPower").empty() || !field(node,"splitOffsetMM").empty() ||
            !field(node,"splitRotation").empty())
            throw std::invalid_argument("Split controls require a split diopter.");
        const auto glass=vxCore::optics::indices(vxCore::optics::dLine);
        auto face=[&](double z,double radius,vxCore::optics::Glass medium,double clear,bool cylinder) {
            add({z*scale,radius*scale,glass[medium],2*clear*scale},cylinder);
        };
        vxCore::optics::takingLens(face);
        vxCore::optics::cylindricalGroups(face);
    } else if (model=="\"spherical\"") {
        if (file.size()<3 || file.front()!='"' || file.back()!='"')
            throw std::invalid_argument("Spherical cameras require a lensFile.");
        const auto path=dir/unquote(file);
        std::ifstream lens(path);
        if (!lens) throw std::invalid_argument("Cannot open lens file "+path.string());
        std::string line;
        while (std::getline(lens,line)) {
            std::istringstream row(line.substr(0,line.find('#')));
            row.imbue(std::locale::classic());
            if ((row>>std::ws).eof()) continue;
            Surface s;
            if (!(row>>s.z>>s.radius>>s.index>>s.diameter) || !(row>>std::ws).eof() ||
                !(s.z>=0 && s.index>=1 && s.diameter>0 && (s.radius==0 || std::abs(s.radius)>s.diameter/2)))
                throw std::invalid_argument("Invalid spherical lens surface in "+path.string());
            add(s);
        }
        if (lens.bad() || count<2 || prev.index!=1)
            throw std::invalid_argument("Expected at least two lens surfaces ending in air.");
    } else {
        throw std::invalid_argument("Focus picking supports spherical, anamorphic, triplet, thin and legacy cameras.");
    }
    if (!iris) throw std::invalid_argument("stopZMM must lie in an unobstructed air gap.");
    a+=(focus-prev.z)*c;
    b+=(focus-prev.z)*d;
    if (!(focus>prev.z && a<0 && c<0 && -b/a>0 && std::isfinite(-b/a) &&
          std::isfinite(-1/c) && std::isfinite(-focus/a)))
        throw std::invalid_argument("The lens cannot focus this close. Choose a more distant surface.");
    const double y=-focus/a;
    const double x=anamorphic?vxCore::optics::alignAnamorphic(horizontal,scale,focus,-b/a):y;
    return {x,y};
}

} // namespace

void validateFocusDistance(const Node &camera, double distance, const Path &dir) {
    if (camera.type!="vxCamera") throw std::invalid_argument("Select a camera to set focus.");
    if (!(distance>0 && std::isfinite(distance)))
        throw std::invalid_argument("Focus distance must be finite and positive.");
    if (!field(camera,"lensModel").empty()) physicalScales(camera,distance,dir);
    else if (!field(camera,"lensFile").empty() || !field(camera,"stopZMM").empty() ||
             !field(camera,"anamorphicScale").empty())
        throw std::invalid_argument("Missing lensModel for physical camera settings.");
}

double focusDistance(const Node &camera, Vec world, const Path &dir) {
    if (!camera.active()) throw std::invalid_argument("Select an active camera to set focus.");
    const auto p=cameraSpace(camera,world);
    const auto depth=(p.x+p.z)*std::sqrt(.5);
    if (!(depth>0 && std::isfinite(depth) && std::isfinite(p.y)))
        throw std::invalid_argument("Choose a surface in front of the saved camera.");
    const auto distance=(!field(camera,"lensModel").empty() || scalar(camera,"thinLens",0)!=0)
        ? depth : p.length();
    validateFocusDistance(camera,distance,dir);
    return distance;
}

FocusScales focusImageScales(const Node &camera, double distance, const Path &dir) {
    try { return physicalScales(camera,distance,dir); }
    catch (const std::invalid_argument &) { return {44.56,44.56}; }
}

} // namespace studio
