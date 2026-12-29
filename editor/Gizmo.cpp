#include "Gizmo.h"
#include <algorithm>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace studio {
namespace {
constexpr double pi=3.14159265358979323846;
constexpr Vec world[]={{1,0,0},{0,1,0},{0,0,1}};

double segmentDistance(Point p,Point a,Point b) {
    Point v=b-a;
    if (v.dot(v)==0) return (p-a).length();
    return (p-a-v*std::clamp((p-a).dot(v)/v.dot(v),0.,1.)).length();
}

double ringDistance(const Axis &axis,Point p) {
    double best=1e10;
    Point prev=axis.major;
    for (int k=1;k<=96;++k) {
        Point next=axis.ring(k*2*pi/96);
        best=std::min(best,segmentDistance(p,prev,next));
        prev=next;
    }
    return best;
}

bool uniform(const std::string &type) { return type=="vxSphere" || type=="vxGrid"; }
bool primitive(const std::string &type) { return uniform(type) || type=="vxCylinder"; }

std::string dimension(double n) {
    if (!(n>0) || !std::isfinite(n)) throw std::invalid_argument("Invalid object size");
    std::ostringstream os;
    os<<std::setprecision(17)<<n;
    return os.str();
}
} // namespace

double Axis::angle(Point p) const {
    return std::atan2(p.dot(minor)/minor.dot(minor),p.dot(major)/major.dot(major));
}

Gizmo Gizmo::project(const Item &item,Vec localCenter,const Camera &camera,
                     double x,double y,double width,double height,Tool tool) {
    Gizmo g;
    if (tool==Tool::Select || item.type=="vxPlane" || width<1 || height<1 ||
        (tool==Tool::Rotate && primitive(item.type))) return g;
    const auto rel=item.model.point(localCenter)-camera.eye();
    const double z=rel.dot(camera.forward);
    if (!(z>std::max(.0001,camera.distance*.0005) && z<std::max(500.,camera.distance*200))) return g;
    const Vec right=camera.right(), up=right.cross(camera.forward);
    const double sx=width/(2*camera.tanX*z), sy=height/(2*camera.tanY*z);
    const double px=rel.dot(right)*sx, py=rel.dot(up)*sy;
    if (!(std::abs(px)<=width*.5 && std::abs(py)<=height*.5)) return g;
    g.tool=tool;
    g.center={x+width*.5+px,y+height*.5+py};
    g.radius=std::min({76.,width*.21,height*.21});
    g.dx=right*(1/sx);
    g.dy=up*(1/sy);
    g.cylinder=item.type=="vxCylinder";
    if (tool==Tool::Scale && uniform(item.type)) return g;
    const Vec sight=rel.unit(camera.forward);
    for (int i=0;i<3;i++) {
        auto &a=g.axes[i];
        a.visible=true;
        if (tool==Tool::Rotate) {
            // Orthographic widget at the pivot. Keep edge-on rings wide
            // enough to grab, preserving the sign of the projected rotation.
            auto u=sight.cross(world[i]).unit(world[(i+1)%3]);
            auto v=world[i].cross(u);
            auto project=[&](Vec d) {
                const auto projected=d-rel*(d.dot(camera.forward)/z);
                return Point{right.dot(projected),up.dot(projected)};
            };
            Point large=project(u), small=project(v);
            a.major=large*(g.radius/large.length());
            Point perpendicular{-a.major.y,a.major.x};
            double ratio=std::clamp(std::abs(sight.dot(world[i])),.22,1.);
            a.minor=perpendicular*(small.dot(perpendicular)<0 ? -ratio : ratio);
            continue;
        }

        // The derivative includes depth change for a pivot off the optical axis.
        const Vec d=tool==Tool::Move ? world[i] : item.model.axis(i).unit(world[i]);
        Point dir{sx*d.dot(right)-px*d.dot(camera.forward)/z,
                  sy*d.dot(up)-py*d.dot(camera.forward)/z};
        double length=dir.length();
        if (length<sx*.1) {
            // A head-on axis has no useful projected length. Make its grip
            // diagonal and use a bounded sensitivity for depth changes.
            dir={.7071067811865475,-.7071067811865475};
            length=1;
            a.unitsPerPoint=1/sx;
        } else a.unitsPerPoint=1/std::max(length,.28*sx);
        dir=dir*(1/length);
        // Keep each handle separately pickable even along a principal axis.
        for (int step=0;step<6;step++) {
            bool overlap=false;
            for (int j=0;j<i;j++) overlap|=dir.dot(g.axes[j].tip)>.95*g.radius;
            if (!overlap) break;
            dir={.8660254037844386*dir.x-.5*dir.y,.5*dir.x+.8660254037844386*dir.y};
        }
        a.tip=dir*g.radius;
        a.label=dir*(g.radius+13);
    }
    if (tool==Tool::Rotate) {
        // Label each ring away from the other two arcs and their intersections.
        for (int i=0;i<3;i++) {
            auto &a=g.axes[i];
            double best=-1e12;
            for (int k=0;k<24;k++) {
                auto p=a.ring(k*pi/12);
                double score=1e9;
                for (int j=0;j<3;j++) if (j!=i) {
                    score=std::min(score,ringDistance(g.axes[j],p));
                    if (j<i) score=std::min(score,(p-g.axes[j].label).length()*.55);
                }
                score+=.04*p.length();
                if (score>best) { best=score; a.label=p; }
            }
        }
    }
    return g;
}

Handle Gizmo::hit(Point position) const {
    if (!visible()) return Handle::None;
    const auto p=position-center;
    if (tool!=Tool::Rotate && p.length()<=11) return Handle::Center;
    Handle result=Handle::None;
    double nearest=8;
    for (int i=0;i<3;++i) if (axes[i].visible) {
        const auto &a=axes[i];
        if ((p-a.label).length()<10) return Handle(i);
        double d=tool==Tool::Rotate ? ringDistance(a,p) : segmentDistance(p,a.tip*.14,a.tip);
        if (d<nearest) { result=Handle(i); nearest=d; }
    }
    return result;
}

void Drag::begin(const Gizmo &g,Handle h,Point p,const Matrix &model,Vec center) {
    *this={};
    if (!g.visible() || h==Handle::None ||
        (h==Handle::Center ? g.tool==Tool::Rotate : !g.axes[int(h)].visible)) return;
    gizmo=g; handle=h; start=p; initial=preview=model; localCenter=center;
    if (g.tool==Tool::Rotate) lastAngle=g.axes[int(h)].angle(p-g.center);
    if (g.tool==Tool::Scale) value=1;
}

void Drag::update(Point p,bool snap) {
    if (!active()) return;
    const auto delta=p-start;
    const bool center=handle==Handle::Center;
    const int i=center ? 0 : int(handle);
    const auto &axis=gizmo.axes[i];
    auto quantize=[&](double v,double step) { return snap?std::round(v/step)*step:v; };
    preview=initial;
    if (gizmo.tool==Tool::Move) {
        Vec offset;
        if (center) {
            const auto x=quantize(delta.x*gizmo.dx.length(),.1);
            const auto y=quantize(delta.y*gizmo.dy.length(),.1);
            offset=gizmo.dx.unit({})*x+gizmo.dy.unit({})*y;
            value=offset.length();
        } else {
            value=quantize(delta.dot(axis.tip)/gizmo.radius*axis.unitsPerPoint,.1);
            offset=world[i]*value;
        }
        preview.set(3,initial.axis(3)+offset);
        return;
    }
    if (gizmo.tool==Tool::Rotate) {
        if ((p-gizmo.center).length()>4) {
            double angle=axis.angle(p-gizmo.center);
            angleSum+=std::remainder(angle-lastAngle,2*pi);
            lastAngle=angle;
        }
        value=quantize(angleSum,pi/12);
        if (std::abs(value)<1e-12) return;
        const double c=std::cos(value), s=std::sin(value);
        const Vec n=world[i];
        for (int k=0;k<3;k++) {
            const auto a=initial.axis(k);
            preview.set(k,a*c+n.cross(a)*s+n*((1-c)*n.dot(a)));
        }
    } else {
        const double stretch=center ? delta.x+delta.y : delta.dot(axis.tip)/gizmo.radius;
        value=std::clamp(quantize(1+stretch/gizmo.radius,.1),.01,100.);
        if (value==1) return;
        for (int k=0;k<3;k++) {
            if (center || i==k || (gizmo.cylinder && i!=1 && k!=1))
                preview.set(k,initial.axis(k)*value);
        }
    }
    // Local origin and visible center can differ considerably on scanned objects.
    preview.set(3,initial.axis(3)+(initial.point(localCenter)-preview.point(localCenter)));
}

void Group::add(const Item &obj,Vec localCenter) {
    const auto p=obj.model.point(localCenter);
    // Compensate cancellation, e.g. a small placement between distant ones.
    auto accumulate=[](double &sum,double &error,double x) {
        const double next=sum+x;
        error+=std::abs(sum)>=std::abs(x) ? (sum-next)+x : (x-next)+sum;
        sum=next;
    };
    accumulate(sum.x,correction.x,p.x);
    accumulate(sum.y,correction.y,p.y);
    accumulate(sum.z,correction.z,p.z);
    uniformOnly|=primitive(obj.type);
    ++count;
}

Vec Group::pivot() const {
    if (!count) return {};
    const auto p=sum+correction;
    return {p.x/count,p.y/count,p.z/count};
}

Item Group::widget() const {
    Item item{};
    item.type="vxGeometry";
    item.model.set(3,pivot());
    return item;
}

Matrix Group::preview(const Item &obj,const Matrix &m,Tool tool) const {
    Matrix result=obj.model;
    if (count==0 || obj.type=="vxPlane" || tool==Tool::Select) return result;
    const auto center=pivot(), origin=obj.model.axis(3);
    if (tool==Tool::Move) {
        result.set(3,origin+(m.axis(3)-center));
        return result;
    }
    // The widget starts with identity axes. Apply its linear transform in
    // world space to every basis and to each offset from the common pivot.
    // Use the change in offset to keep untouched coordinates bit-exact.
    const auto offset=origin-center;
    const auto change=(m.axis(0)-world[0])*offset.x+(m.axis(1)-world[1])*offset.y+
                      (m.axis(2)-world[2])*offset.z;
    result.set(3,origin+change);
    // Primitive axes encode sizes. Their centers can orbit, but their
    // orientations remain fixed by the renderer.
    if (tool==Tool::Rotate && primitive(obj.type)) return result;
    for (int i=0;i<3;++i) {
        const auto v=obj.model.axis(i);
        result.set(i,m.axis(0)*v.x+m.axis(1)*v.y+m.axis(2)*v.z);
    }
    return result;
}

Fields editsFor(const Node &node,const Matrix &preview,Tool tool) {
    if (!node.active() || !movable(node) || node.type=="vxPlane") return {};
    for (double v:preview.m) if (!std::isfinite(v))
        throw std::invalid_argument("Non-finite transformation");
    if (tool==Tool::Move) {
        auto m=Matrix::from(node);
        m.set(3,preview.axis(3));
        return {{"transform",m.str()}};
    }
    if (tool==Tool::Select) return {};
    if (primitive(node.type)) {
        if (tool!=Tool::Scale) return {};
        const auto width=preview.axis(0).length();
        if (node.type=="vxCylinder") {
            const auto height=preview.axis(1).length();
            Fields fields;
            if (width!=number(node,"radius")) fields.emplace_back("radius",dimension(width));
            if (height!=number(node,"height")) fields.emplace_back("height",dimension(height));
            return fields;
        }
        return {{node.type=="vxGrid"?"size":"radius",dimension(width)}};
    }
    return {{"transform",preview.str()}};
}

Fields groupEditsFor(const Node &node,const Matrix &preview,Tool tool) {
    if (tool==Tool::Select || !node.active() || !movable(node) || node.type=="vxPlane") return {};
    const auto saved=Matrix::from(node);
    if (!primitive(node.type))
        return saved.m==preview.m ? Fields{} : editsFor(node,preview,tool);

    // Group scaling may change both position and dimensions. Preserve the
    // source transform's basis instead of serializing the preview proxy axes.
    Fields fields;
    const auto from=saved.axis(3), to=preview.axis(3);
    if (from.x!=to.x || from.y!=to.y || from.z!=to.z)
        fields=editsFor(node,preview,Tool::Move);
    const auto *sizeKey=node.type=="vxGrid"?"size":"radius";
    if (tool==Tool::Scale && (node.type=="vxCylinder" ||
        number(node,sizeKey,1.)!=preview.axis(0).length())) {
        auto dimensions=editsFor(node,preview,Tool::Scale);
        for (auto &field:dimensions) fields.push_back(std::move(field));
    }
    return fields;
}
} // namespace studio
