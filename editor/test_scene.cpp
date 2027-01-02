#include "Scene.h"
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace studio;
namespace fs=std::filesystem;
void check(bool condition,const char *why) {
    if (!condition) throw std::runtime_error(why);
}

void instances(const fs::path &from,const fs::path &to) {
    Document doc;
    doc.append("node\n{\nname = \"copper\"\ntype = \"vxShader\"\nconductor = \"copper\"\n}");
    doc.append("node\n{\nname = \"quartz\"\ntype = \"vxShader\"\nroughness = 0.48\n}");
    const auto venus=doc.append(R"(node
{
name = "venus"
type = "vxGeometry"
    filePath = "../garden/venus.ply"
    shader = "copper"
    smoothAngle = 55
    transform = [1 0 0 0 0 1 0 0 0.3 0 -1 0 -1.6000000000000001 -2.8985788750590844 2.5 1]
})");
    const auto before=doc.serialize();
    const auto originalCount=doc.nodes().size();
    const auto first=addInstance(doc,venus);
    const auto proto=first-1;
    const auto after=doc.serialize();
    check(first==originalCount+1 && after.compare(0,before.size(),before)==0,"Changed visible source");
    check(doc.nodes()[proto].get("prototype")=="1" && doc.nodes()[proto].get("transform").empty() &&
          doc.nodes()[first].get("source")==doc.nodes()[proto].get("name"),"Invalid prototype");
    check(doc.nodes()[first].get("transform")==doc.nodes()[venus].get("transform"),"Lost precision");
    check(doc.undo() && doc.serialize()==before,"Creating an instance should undo atomically");
    check(doc.redo() && doc.serialize()==after,"Instance redo lost the source");
    const auto second=addInstance(doc,venus);
    check(second==first+1 && doc.nodes()[second].get("source")==doc.nodes()[first].get("source"),
          "Matching prototype not reused");
    check(doc.setMany(second,{{"shader","\"quartz\""},{"color","10 30 90"}}),"Material override");
    const auto third=addInstance(doc,second);
    check(doc.nodes()[third].get("source")==doc.nodes()[first].get("source") &&
          doc.nodes()[third].get("shader")=="\"quartz\"" && doc.nodes()[third].get("color")=="10 30 90",
          "Instance copied the wrong material or referenced another placement");
    const auto fourth=addInstance(doc,proto);
    check(doc.nodes()[fourth].get("transform")==Matrix{}.str(),"Prototype placement needs an identity matrix");
    const auto places=items(doc,from);
    check(places.size()==items(Document::parse(before),from).size()+4,"Prototype became visible");
    const auto &inherited=places[places.size()-4], &overridden=places[places.size()-2];
    check(inherited.metal==1 && overridden.metal==0 && overridden.color.z==90./256 &&
          inherited.key==overridden.key && overridden.smooth,"Wrong material or no mesh sharing");
    Matrix m=inherited.model;
    m.set(3,{9.000000000000002,1,2});
    doc.setBatch({{first,{{"transform",m.str()}}},{third,{{"transform",m.str()}}}});
    const auto saved=copyInDirectory(doc,from,to);
    auto reloaded=Document::parse(saved);
    const auto reprojected=items(reloaded,to);
    check(reloaded.serialize()==saved && reprojected.size()==places.size(),"Lost placements on reopen");
    for (size_t i=0;i<places.size();i++) {
        const auto &a=places[i], &b=reprojected[i];
        check(a.key==b.key && a.node==b.node && a.metal==b.metal && a.roughness==b.roughness &&
              (a.color-b.color).length()==0,"Instance source changed on Save a Copy");
        check(b.model.m==((a.node==first || a.node==third)?m:a.model).m,"Placement drift on reopen");
    }
    // Same mesh with a different default material needs an independent prototype.
    doc.set(venus,"shader","\"quartz\"");
    const auto another=addInstance(doc,venus);
    check(doc.nodes()[another].get("source")!=doc.nodes()[first].get("source"),"Reused incompatible prototype");
    auto reject=[&](size_t index) {
        const auto original=doc.serialize();
        try { addInstance(doc,index); }
        catch (const std::invalid_argument &) {
            check(doc.serialize()==original,"Rejected instance altered the document");
            return;
        }
        throw std::runtime_error("Invalid mesh instance accepted");
    };
    doc.set(venus,"emission","1 1 1"); reject(venus);
    doc.set(proto,"active","\"false\""); reject(first);
    doc.set(proto,"active","\"true\"");
    m.set(0,{});
    doc.set(first,"transform",m.str()); reject(first);
    doc.set(second,"source","\"venus\""); reject(second);
    check(items(doc,from).size()==places.size()-1,"Invalid placements appeared in OpenGL");
}

int main(int argc,char **argv) {
    const auto root=fs::absolute(argc==2?argv[1]:"..").lexically_normal();
    const auto dir=root/"scenes/brutalist";
    std::ifstream f(dir/"court.vx");
    const auto doc=Document::parse(std::string(std::istreambuf_iterator<char>(f),{}));
    auto scene=items(doc,dir);
    check(scene.size()>=5,"Missing surface");
    const auto &n=doc.nodes().at(2);
    const auto c=Camera::from(n,dir);
    check(c.tanX>.4 && c.tanX<.7 && c.tanY<c.tanX,"Wrong gate");
    const auto original=Matrix::from(n);
    for (int j=0;j<4;++j) check((c.placement().axis(j)-original.axis(j)).length()<1e-8,"Camera round trip");
    const Vec target=c.view().point(c.pivot);
    check((target-Vec{0,0,-c.distance}).length()<1e-9,"Off-axis projection");
    const std::string fixture=R"(#vxR scene
#format ascii 1.0
# reference "cast.ppm"
node
{
name = "a"
type = "vxShader"
    albedoMap = "cast.ppm"
    roughnessMap = "cast.ppm"
    sandStainMap = "deposits.vxh"
}
)";
    auto copy=Document::parse(copyInDirectory(Document::parse(fixture),dir,root/"editor"));
    check(copy.nodes()[0].get("albedoMap")=="\"../scenes/brutalist/cast.ppm\"" &&
        copy.nodes()[0].get("roughnessMap")==copy.nodes()[0].get("albedoMap") &&
        copy.nodes()[0].get("sandStainMap")=="\"../scenes/brutalist/deposits.vxh\"" &&
        copy.serialize().find("# reference \"cast.ppm\"")!=std::string::npos,"Path rebasing");
    auto rebased=Document::parse(copyInDirectory(doc,dir,root/"editor"));
    validatePreview(doc);
    check(sceneAssets(doc,dir)==sceneAssets(rebased,root/"editor"),"Snapshot dependencies changed");
    check(sceneAssets(copy,root/"editor")==std::vector<fs::path>{dir/"cast.ppm",dir/"deposits.vxh"},"Texture dependencies");
    bool rejected=false;
    try { validatePreview(copy); } catch (const std::runtime_error &) { rejected=true; }
    check(rejected,"Preview without settings");
    for (auto key:{"dollyStart","dollyEnd"}) {
        auto still=doc;
        still.append(std::string("node\n{\nname = \"dolly_test\"\ntype = \"vxClock\"\nstart = 0\nend = 1\n")+key+" = 0.0\n}\n");
        bool dolly=false;
        try { validatePreview(still); } catch (const std::runtime_error &) { dolly=true; }
        check(dolly,"Even a single dolly frame cannot use live preview");
    }
    auto other=items(rebased,root/"editor");
    for (size_t i=0;i<scene.size();++i)
        check(other.at(i).key==scene[i].key,"Asset changed on save");
    instances(dir,root/"editor");
    std::cout<<"Scene tests passed\n";
}
