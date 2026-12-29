#include "Gizmo.h"
#include <iostream>
#include <stdexcept>

using namespace studio;

namespace {
void check(bool ok, const char *why) {
    if (!ok) throw std::runtime_error(why);
}

bool near(Vec a, Vec b) { return (a-b).length()<1e-9; }

Gizmo project(const Item &item, Vec center, Tool tool) {
    // Offset 16:9 gate, 100 viewport points per unit at the default focus.
    return Gizmo::project(item,center,Camera{},37,61,960,540,tool);
}

void transforms() {
    Item mesh{};
    mesh.type="vxGeometry";
    Matrix &m=mesh.model;
    m.set(0,{0,2,0});
    m.set(1,{0,0,3});
    m.set(2,{4,0,0});
    const Vec pivot{.5,-.25,.125};
    m.set(3,m.point(pivot)*-1); // Noncentral mesh origin, bounds center at world zero.

    const auto move=project(mesh,pivot,Tool::Move);
    check(move.visible() && (move.center-Point{517,331}).length()<1e-9,"Wrong gate or pivot");
    check(move.hit(move.center)==Handle::Center,"Move center");
    check(move.hit(move.center+move.axes[1].tip*.7)==Handle::Y,"Move shaft");
    check(move.hit(move.center+move.axes[2].label)==Handle::Z,"Depth label");
    check(move.hit({0,0})==Handle::None,"Hit beyond gizmo");
    const Point x=move.center+move.axes[0].tip;
    check(x.x<move.center.x && move.hit(x)==Handle::X,"World X handle");

    Drag d;
    d.begin(move,Handle::X,x,m,pivot);
    d.update(x+Point{-36,20},false);
    check(near(d.preview.point(pivot),{.36,0,0}),"World X movement");
    d.update(x+Point{-36,20},true);
    check(near(d.preview.point(pivot),{.4,0,0}),"Movement snapping");
    d.begin(move,Handle::Center,move.center,m,pivot);
    d.update(move.center+Point{30,-40},false);
    check(near(d.preview.point(pivot),{-.3,-.4,0}),"Movement in camera plane");
    for (int i=0;i<3;++i) check(near(d.preview.axis(i),m.axis(i)),"Move changed basis");
    Item moved=mesh;
    moved.model=d.preview;
    check((project(moved,pivot,Tool::Move).center-Point{547,291}).length()<1e-9,"Reprojected handle drift");

    const auto scale=project(mesh,pivot,Tool::Scale);
    const Point tip=scale.axes[0].tip;
    check(tip.y>0 && scale.hit(scale.center+tip)==Handle::X,"Scale uses local axes");
    d.begin(scale,Handle::X,scale.center+tip,m,pivot);
    d.update(scale.center+tip*2,false);
    check(near(d.preview.axis(0),{0,4,0}) && near(d.preview.axis(1),m.axis(1)) &&
          near(d.preview.axis(2),m.axis(2)),"Local X scale");
    check(near(d.preview.point(pivot),{}),"Scale displaced pivot");
    d.update(scale.center+tip*1.37,true);
    check(near(d.preview.axis(0),{0,2.8,0}),"Scale snapping");
    check(scale.hit(scale.center)==Handle::Center,"Uniform scale grip");
    d.begin(scale,Handle::Center,scale.center,m,pivot);
    d.update(scale.center+Point{50,50},false);
    const auto factor=d.preview.axis(0).length()/m.axis(0).length();
    check(factor>1 && near(d.preview.point(pivot),{}),"Uniform scale pivot");
    for (int i=0;i<3;++i) check(near(d.preview.axis(i),m.axis(i)*factor),"Nonuniform scaling");

    const auto rotate=project(mesh,pivot,Tool::Rotate);
    const Point r=rotate.axes[2].ring(.7);
    check(rotate.hit(rotate.center+r)==Handle::Z,"World Z ring");
    d.begin(rotate,Handle::Z,rotate.center+r,m,pivot);
    // The camera faces +Z, so a positive quarter turn appears clockwise.
    d.update(rotate.center+Point{r.y,-r.x},false);
    check(near(d.preview.axis(0),{-2,0,0}) && near(d.preview.axis(1),{0,0,3}) &&
          near(d.preview.axis(2),{0,4,0}),"World Z rotation or scale changed");
    check(near(d.preview.point(pivot),{}),"Rotation displaced pivot");
    const double degree=std::acos(-1.)/180.;
    d.update(rotate.center+r*std::cos(17*degree)+Point{r.y,-r.x}*std::sin(17*degree),true);
    check(near(d.preview.axis(0),{-2*std::sin(15*degree),2*std::cos(15*degree),0}),"Rotation snapping");

    // Cross the atan2 branch cut, then keep moving through a full revolution.
    auto ringPoint=[&](double degrees) { return rotate.center+rotate.axes[2].ring(degrees*degree); };
    d.begin(rotate,Handle::Z,ringPoint(170),m,pivot);
    for (double a=190;a<=550;a+=20) d.update(ringPoint(a),false);
    check(std::abs(d.value-380*degree)<1e-10,"Rotation jumped at wraparound");
    d.begin(rotate,Handle::Center,rotate.center,m,pivot);
    check(!d.active(),"Invalid rotation grip");
    check(!project(mesh,pivot,Tool::Select).visible(),"Select mode has a gizmo");
    for (double elevation : {-1.55,0.,.6,1.55}) for (double azimuth : {0.,.78,1.57,3.14,4.7}) {
        Camera camera;
        camera.orbit(azimuth,elevation);
        for (auto tool : {Tool::Move,Tool::Scale,Tool::Rotate}) {
            auto g=Gizmo::project(mesh,pivot,camera,0,0,960,540,tool);
            for (int i=0;i<3;i++) {
                check(g.hit(g.center+g.axes[i].label)==Handle(i),"Axis label obscured after orbit");
                if (tool!=Tool::Rotate)
                    check(g.hit(g.center+g.axes[i].tip)==Handle(i),"Axis tip obscured after orbit");
            }
        }
    }

    m.set(3,{0,0,-20});
    check(!project(mesh,pivot,Tool::Move).visible(),"Gizmo behind eye");
    m.set(3,{0,0,2000});
    check(!project(mesh,pivot,Tool::Rotate).visible(),"Gizmo beyond far clip");
}

void instance() {
    Document doc;
    doc.append("node\n{\nname = \"source\"\ntype = \"vxGeometry\"\nprototype = 1\nfilePath = \"test.ply\"\n}");
    for (auto name:{"a","b"})
        doc.append(std::string("node\n{\nname = \"")+name+"\"\ntype = \"vxInstance\"\nsource = \"source\"\n}");
    const auto before=doc.serialize();
    auto copies=items(doc,{});
    check(copies.size()==2 && copies[0].key==copies[1].key,"Expected a shared mesh");
    const auto &a=copies.front();
    auto move=project(a,{},Tool::Move);
    Drag d;
    d.begin(move,Handle::Center,move.center,a.model,{});
    d.update(move.center+Point{50,20},false);
    check(doc.setMany(a.node,editsFor(doc.nodes()[a.node],d.preview,Tool::Move)),"Instance edit missing");
    const auto changed=items(doc,{});
    check(near(changed[0].model.axis(3),{-.5,.2,0}),"Wrong instance translation");
    check(near(changed[1].model.axis(3),{}) && doc.nodes()[0].get("transform").empty(),"Shared mesh was edited");
    check(doc.undo() && doc.serialize()==before,"Instance undo changed the source");
}

void primitive(const std::string &type, const std::string &key) {
    const bool cylinder=type=="vxCylinder";
    Document doc;
    doc.append("node\n{\nname = \"shape\"\ntype = \""+type+"\"\n"+key+" = 1.5\n"+
               (cylinder?"height = 3\n":"")+"transform = [0 2 0 0 -3 0 0 0 0 0 4 0 0 0 0 1]\n}");
    const auto before=doc.serialize();
    const auto original=Matrix::from(doc.nodes()[0]);
    const auto item=items(doc,{}).at(0);
    Matrix moved=item.model;
    moved.set(3,{1,2,3});
    check(doc.setMany(0,editsFor(doc.nodes()[0],moved,Tool::Move)),"Missing primitive move");
    const auto saved=Matrix::from(doc.nodes()[0]);
    check(near(saved.axis(3),moved.axis(3)),"Primitive move lost");
    for (int i=0;i<3;++i) check(near(saved.axis(i),original.axis(i)),"Move baked dimensions into transform");
    check(doc.undo() && doc.serialize()==before,"Primitive move undo");

    const auto scale=project(item,{},Tool::Scale);
    check(scale.hit(scale.center)==Handle::Center,"Primitive center grip");
    check(!project(item,{},Tool::Rotate).visible(),"Unsupported primitive rotation");
    if (!cylinder) {
        for (const auto &a:scale.axes) check(!a.visible,"Unexpected nonuniform grip");
    }
    auto resize=[&](Handle handle, Point offset, Point delta, double radial, double vertical) {
        const auto p=scale.center+offset;
        check(scale.hit(p)==handle,"Primitive scale grip");
        Drag d;
        d.begin(scale,handle,p,item.model,{});
        d.update(p+delta,false);
        check(doc.setMany(0,editsFor(doc.nodes()[0],d.preview,Tool::Scale)),"Missing primitive scale");
        const auto &node=doc.nodes()[0];
        check(std::abs(number(node,key)-radial)<1e-9,"Wrong radius or grid size");
        if (cylinder) check(std::abs(number(node,"height")-vertical)<1e-9,"Wrong cylinder height");
        const auto reloaded=items(doc,{}).at(0);
        for (int i=0;i<4;++i) check(near(reloaded.model.axis(i),d.preview.axis(i)),"Preview differs from saved shape");
        check(doc.undo() && doc.serialize()==before,"Scale must undo in one step");
    };
    if (cylinder) {
        resize(Handle::Y,scale.axes[1].tip,scale.axes[1].tip,1.5,6);
        resize(Handle::X,scale.axes[0].tip,scale.axes[0].tip,3,3);
    }
    resize(Handle::Center,{},{0,scale.radius},3,6);
}
} // namespace

int main() {
    transforms();
    instance();
    primitive("vxSphere","radius");
    primitive("vxGrid","size");
    primitive("vxCylinder","radius");
    std::cout<<"Gizmo tests passed\n";
}
