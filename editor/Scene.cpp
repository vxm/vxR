#include "Scene.h"
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace fs = std::filesystem;
namespace studio {

std::string unquote(const std::string &s) {
    return s.size()>=2 && s.front()=='"' && s.back()=='"' ? s.substr(1,s.size()-2) : s;
}

double number(const Node &node, const std::string &key, double fallback) {
    double x;
    std::istringstream input(node.get(key));
    return input>>x && std::isfinite(x) ? x : fallback;
}

static Vec vector(const Node &node, const std::string &key, Vec fallback={}) {
    Vec v;
    std::istringstream input(node.get(key));
    return input>>v.x>>v.y>>v.z ? v : fallback;
}

Matrix Matrix::operator*(const Matrix &b) const {
    Matrix out;
    out.m.fill(0);
    for (int j=0; j<4; ++j)
        for (int i=0; i<4; ++i)
            for (int k=0; k<4; ++k)
                out.m[4*j+i]+=m[4*k+i]*b.m[4*j+k];
    return out;
}

std::string Matrix::str() const {
    std::ostringstream out;
    out << '[' << std::setprecision(17);
    for (int i=0; i<16; ++i) out << (i?" ":"") << m[i];
    return out.str()+"]";
}

Matrix Matrix::from(const Node &node) {
    std::istringstream input(node.get("transform"));
    char bracket;
    Matrix result;
    if (!(input>>bracket) || bracket!='[') return {};
    for (auto &value:result.m) if (!(input>>value)) return {};
    return result;
}

Matrix Camera::view() const {
    const Vec r=right(), u=r.cross(forward), p=eye();
    return {{r.x,u.x,-forward.x,0, r.y,u.y,-forward.y,0, r.z,u.z,-forward.z,0,
             -r.dot(p), -u.dot(p), forward.dot(p), 1}};
}

Matrix Camera::projection(double n, double f) const {
    return {{1/tanX,0,0,0, 0,1/tanY,0,0, 0,0,-(f+n)/(f-n),-1, 0,0,-2*f*n/(f-n),0}};
}

Matrix Camera::placement() const {
    Matrix pose;
    const auto r=right();
    pose.set(0,(forward-r)*std::sqrt(.5));
    pose.set(1,r.cross(forward));
    pose.set(2,(forward+r)*std::sqrt(.5));
    pose.set(3,eye());
    return pose;
}

void Camera::orbit(double x, double y) {
    const double az=std::atan2(forward.x,forward.z)+x;
    const double el=std::clamp(std::asin(std::clamp(forward.y,-1.,1.))+y,-1.564,1.564);
    forward={std::sin(az)*std::cos(el),std::sin(el),std::cos(az)*std::cos(el)};
    up={0,1,0};
}

// First-order image scale at the current focus. Full pupil tracing belongs to vxR.
static double imageScale(const Node &node, const fs::path &dir, double distance) {
    std::ifstream lens(dir/unquote(node.get("lensFile")));
    double a=1, c=0, n=1, z=0;
    std::string line;
    while (std::getline(lens,line)) {
        double position, radius, index, diameter;
        if (!(std::istringstream(line)>>position>>radius>>index>>diameter)) continue;
        a+=(position-z)*c/n;
        if (radius!=0) c-=(index-n)*a/radius;
        n=index;
        z=position;
    }
    const double focus=distance*number(node,"lensMmPerUnit",85);
    a+=(focus-z)*c;
    return a<0 && focus>z ? -focus/a : 44.56;
}

Camera Camera::from(const Node &node, const fs::path &dir) {
    const auto pose=Matrix::from(node);
    Camera camera;
    camera.forward=(pose.axis(0)+pose.axis(2)).unit({0,0,1});
    camera.up=pose.axis(1).unit({0,1,0});
    camera.distance=std::max(.01,number(node,"focusDistance",8));
    camera.pivot=pose.axis(3)+camera.forward*camera.distance;
    const auto h=std::tan(number(node,"verticalAperture",1.8)*.5);
    const auto v=std::tan(number(node,"horizontalAperture",1.2332671535)*.5);
    const double x=node.get("lensModel").empty() ? h/number(node,"focalLength",2.58) :
        number(node,"sensorWidthMM",46.22)/(2*imageScale(node,dir,camera.distance));
    camera.tanX=std::isfinite(x) && x>0 ? x : .6;
    camera.tanY=h>0 && v>0 ? camera.tanX*v/h : camera.tanX*9/16;
    return camera;
}

Mesh Item::load() const {
    if (type=="vxGeometry") return loadPLY(path,smooth);
    if (type=="vxHeightField") return loadHeight(path,width,depth,scale);
    if (type=="vxCylinder") return cylinderMesh();
    if (type=="vxSphere") return sphereMesh();
    if (type=="vxPlane") return planeMesh();
    return boxMesh();
}

bool movable(const Node &node) {
    return (node.type=="vxGeometry" && !number(node,"prototype")) || node.type=="vxHeightField" ||
           node.type=="vxSphere" || node.type=="vxCylinder" || node.type=="vxGrid" ||
           node.type=="vxInstance" || node.type=="vxCamera" || (!node.get("transform").empty() && !number(node,"prototype"));
}

namespace {
// Match vxR's reciprocal-basis test in MeshInstance::updateBoundingBox. Shear
// and mirrored placements are both valid, but a singular placement is not.
bool affinePlacement(const Matrix &m) {
    if (m.m[3]!=0 || m.m[7]!=0 || m.m[11]!=0 || m.m[15]!=1) return false;
    const auto a=m.axis(0), b=m.axis(1), c=m.axis(2);
    const auto det=a.dot(b.cross(c));
    return std::isfinite(det) && std::abs(det)>32*std::numeric_limits<double>::epsilon()*
        a.length()*b.length()*c.length();
}

bool hasMeshPath(const Node &n) {
    const auto path=n.get("filePath");
    return path.size()>2 && path.front()=='"' && path.back()=='"';
}

bool prototype(const Node &n) {
    return n.type=="vxGeometry" && n.active() && n.get("prototype")=="1" &&
           hasMeshPath(n) && Matrix::from(n).m==Matrix{}.m;
}

bool emissive(const Node &n) {
    for (const auto &f:n.fields)
        if (f.key=="interiorEmission" || f.key.rfind("emission",0)==0) return true;
    return false;
}

std::string fields(const Node &n,std::initializer_list<const char *> keys) {
    std::string result;
    for (const auto key:keys) {
        const auto value=n.get(key);
        if (!value.empty()) result+="    "+std::string(key)+" = "+value+"\n";
    }
    return result;
}
} // namespace

size_t addInstance(Document &doc,size_t selected) {
    const auto &n=doc.nodes().at(selected);
    const bool placement=n.type=="vxInstance";
    if (!n.active() || (!placement && n.type!="vxGeometry"))
        throw std::invalid_argument("Select an active mesh, prototype or instance.");
    std::unordered_map<std::string,const Node *> names;
    for (const auto &other:doc.nodes()) names.emplace(other.name,&other);
    auto unique=[&](const std::string &base) {
        std::string name=base;
        for (size_t i=1;names.count(name);++i) name=base+"_"+std::to_string(i);
        return name;
    };
    const Node *source=&n;
    if (placement) {
        auto it=names.find(unquote(n.get("source")));
        if (it==names.end() || !prototype(*it->second))
            throw std::invalid_argument("The instance needs an active, untransformed mesh prototype.");
        source=it->second;
        if (n.get("transform").empty() || !n.get("glassAbsorption").empty())
            throw std::invalid_argument("An instance needs a transform. Glass absorption belongs on its prototype.");
    }
    const auto flag=source->get("prototype","0");
    if (!hasMeshPath(*source) || (flag!="0" && !prototype(*source)))
        throw std::invalid_argument("Check the mesh file and prototype flag. Prototypes require an identity transform.");
    if (emissive(*source) || emissive(n))
        throw std::invalid_argument("vxR supports emission only on standalone meshes.");
    if (!affinePlacement(Matrix::from(n)))
        throw std::invalid_argument("An instance needs an invertible affine transform.");
    if (!source->get("glassAbsorption").empty() &&
        (!source->get("smoothAngle").empty() || !source->get("shadowTransmit").empty() ||
         (placement && (!n.get("shader").empty() || !n.get("shadowTransmit").empty()))))
        throw std::invalid_argument("Glass instances inherit a flat-shaded dielectric from the prototype.");
    for (const Node *material:{source,&n}) {
        if (material->get("shader").empty()) continue;
        const auto it=names.find(unquote(material->get("shader")));
        if (it==names.end() || !it->second->active() || it->second->type!="vxShader")
            throw std::invalid_argument("Unknown or inactive shader on "+material->name);
    }

    std::vector<std::string> blocks;
    auto sourceName=source->name;
    if (flag=="0") {
        // Never repurpose the visible mesh: other nodes can refer to it by name.
        // Reuse only prototypes with the same shape, shading and optical fields.
        auto meshFields=[](const Node &mesh) {
            return fields(mesh,{"filePath","smoothAngle","shader","color","glassAbsorption","shadowTransmit"});
        };
        const auto signature=meshFields(n);
        auto it=std::find_if(doc.nodes().begin(),doc.nodes().end(),[&](const Node &other) {
            return prototype(other) && !emissive(other) && meshFields(other)==signature;
        });
        if (it!=doc.nodes().end()) sourceName=it->name;
        else {
            sourceName=unique(n.name+"_proto");
            blocks.push_back("node\n{\nname = \""+sourceName+"\"\ntype = \"vxGeometry\"\n"
                             "active = \"true\"\n    prototype = 1\n"+signature+"}\n");
        }
    }
    auto base=source->name;
    if (base.size()>6 && base.compare(base.size()-6,6,"_proto")==0) base.resize(base.size()-6);
    auto name=unique(base+"_instance");
    blocks.push_back("node\n{\nname = \""+name+"\"\ntype = \"vxInstance\"\nactive = \"true\"\n"
                     "    source = \""+sourceName+"\"\n    transform = "+n.get("transform",Matrix{}.str())+"\n"+
                     (placement ? fields(n,{"color","shader","shadowTransmit"}) : "")+"}\n");
    return doc.appendBatch(blocks);
}

std::vector<Item> items(const Document &doc, const fs::path &dir) {
    // Resolve mesh prototypes once, including for scenes with thousands of placements.
    std::unordered_map<std::string,const Node*> shaders,prototypes;
    for (const auto &n:doc.nodes()) {
        if (n.type=="vxShader" && n.active()) shaders[n.name]=&n;
        if (prototype(n) && !emissive(n)) prototypes[n.name]=&n;
    }
    std::vector<Item> result;
    for (size_t i=0; i<doc.nodes().size(); ++i) {
        const auto &node=doc.nodes()[i];
        if (!node.active() || (node.type=="vxGeometry" && number(node,"prototype"))) continue;
        const auto *src=&node;
        if (node.type=="vxInstance") {
            auto it=prototypes.find(unquote(node.get("source")));
            if (it==prototypes.end()) continue;
            src=it->second;
        }
        Item o{};
        o.type=src->type;
        o.key=o.type;
        o.node=i;
        o.model=Matrix::from(node);
        if (node.type=="vxInstance" && (node.get("transform").empty() || !affinePlacement(o.model))) continue;
        if (o.type=="vxGeometry" || o.type=="vxHeightField") {
            o.path=(dir/unquote(src->get("filePath"))).lexically_normal();
            o.smooth=number(*src,"smoothAngle")>0;
            o.key+=":"+o.path.string()+(o.smooth?":smooth":":flat");
            if (o.type=="vxHeightField") {
                std::istringstream(src->get("size"))>>o.width>>o.depth;
                o.scale=number(*src,"heightScale",1);
                o.key+=":"+src->get("size")+":"+src->get("heightScale");
            }
        } else if (o.type=="vxSphere" || o.type=="vxCylinder" || o.type=="vxGrid") {
            const auto r=number(node,o.type=="vxGrid"?"size":"radius",1);
            o.model.set(0,{r,0,0});
            o.model.set(1,{0,number(node,"height",r),0});
            o.model.set(2,{0,0,r});
        } else if (o.type=="vxPlane") {
            const auto axis=unquote(node.get("planeType"));
            Vec p{},u{1,0,0},v{0,0,1};
            if (axis=="X" || axis=="x") { u={0,1,0}; p.x=number(node,"x"); }
            else if (axis=="Y" || axis=="y") p.y=number(node,"y");
            else if (axis=="Z" || axis=="z") { v={0,1,0}; p.z=number(node,"z"); }
            else {
                p=vector(node,"pointA");
                u=(vector(node,"pointB")-p).unit(u);
                v=(vector(node,"pointC")-p).unit(v);
            }
            o.model.set(0,u*100);
            o.model.set(1,v.cross(u).unit({0,1,0}));
            o.model.set(2,v*100);
            o.model.set(3,p);
        } else continue;
        o.color=vector(node,"color",vector(*src,"color",{145,145,145}))*(1./256);
        auto shader=shaders.find(unquote(node.get("shader",src->get("shader"))));
        if (shader!=shaders.end()) {
            const auto &s=*shader->second;
            const auto conductor=unquote(s.get("conductor"));
            o.roughness=number(s,"roughness",.6);
            o.metal=number(s,"metallic",conductor.empty()?0:1);
            if (conductor=="copper") o.color={.93,.45,.24};
            if (conductor=="bronze") o.color={.64,.35,.13};
            if (conductor=="gold") o.color={1,.73,.19};
        }
        result.push_back(std::move(o));
    }
    return result;
}

void validatePreview(const Document &doc) {
    int settings=0;
    for (const auto &node:doc.nodes()) if (node.active()) {
        if (node.type=="vxRenderSettings") ++settings;
        if (node.type=="vxClock" && (number(node,"end",1)-number(node,"start")!=1 ||
            !node.get("dollyStart").empty() || !node.get("dollyEnd").empty() || !node.get("dolly").empty()))
            throw std::runtime_error("Studio previews support single-frame scenes. Use vxR for sequences.");
    }
    if (settings!=1) throw std::runtime_error("A preview needs one active render settings node.");
}

static bool assetKey(const std::string &key) {
    static const std::unordered_set<std::string> assets={
        "filePath","imagePath","albedoMap","roughnessMap","lensFile","densityFile"
    };
    return assets.count(key);
}

std::vector<fs::path> sceneAssets(const Document &doc, const fs::path &directory) {
    std::vector<fs::path> paths;
    for (const auto &node:doc.nodes()) if (node.active())
        for (const auto &field:node.fields) if (assetKey(field.key)) {
            const auto value=unquote(field.value);
            if (!value.empty()) paths.push_back((directory/value).lexically_normal());
        }
    std::sort(paths.begin(),paths.end());
    paths.erase(std::unique(paths.begin(),paths.end()),paths.end());
    return paths;
}

std::string copyInDirectory(const Document &doc, const fs::path &from, const fs::path &to) {
    if (from==to) return doc.serialize();
    std::string result;
    const auto text=doc.serialize();
    size_t cursor=0;
    for (size_t i=0; i<doc.nodes().size(); ++i) for (const auto &field:doc.nodes()[i].fields) {
        if (!assetKey(field.key)) continue;
        const auto path=fs::path(unquote(field.value));
        if (path.empty() || path.is_absolute()) continue;
        const auto relative=(from/path).lexically_normal().lexically_relative(to);
        if (relative.empty()) throw std::runtime_error("Could not rebase asset paths");
        const auto pos=doc.valueOffset(i,field);
        if (pos<cursor || text.compare(pos,field.value.size(),field.value)!=0) throw std::runtime_error("Missing asset path");
        result.append(text,cursor,pos-cursor);
        result+='"'+relative.string()+'"';
        cursor=pos+field.value.size();
    }
    result.append(text,cursor);
    return result;
}
} // namespace studio
