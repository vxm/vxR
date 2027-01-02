#include "PhysicalControls.h"
#include "ABMaterial.h"
#include "FocusPick.h"
#include "NodeGraph.h"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace studio;
namespace fs=std::filesystem;
namespace {
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (0)

Document load(const fs::path &path) {
    std::ifstream input(path);
    CHECK(input);
    return Document::parse({std::istreambuf_iterator<char>(input),{}});
}
std::size_t find(const Document &doc,const std::string &name) {
    for (std::size_t i=0;i<doc.nodes().size();++i)
        if (doc.nodes()[i].name==name) return i;
    throw std::runtime_error("Missing test node "+name);
}
bool has(const PhysicalControls &panel,const std::string &key) {
    return std::any_of(panel.fields.begin(),panel.fields.end(),
                       [&](const auto &c){ return c.key==key; });
}
template<class F>
void reject(const Document &doc,F attempt) {
    const auto before=doc.serialize();
    const auto undo=doc.canUndo(),redo=doc.canRedo();
    try { attempt(); }
    catch(const std::invalid_argument &) {
        CHECK(doc.serialize()==before && doc.canUndo()==undo && doc.canRedo()==redo);
        return;
    }
    throw std::runtime_error("Invalid inspector operation accepted");
}

void camera(const fs::path &dir) {
    auto doc=load(dir/"court.vx");
    const auto original=doc.serialize();
    const auto panel=cameraControls(doc);
    const auto i=panel.index;
    CHECK(i==find(doc,"persp") && panel.pick);
    CHECK(has(panel,"focusDistance") && has(panel,"pupilSampling") && has(panel,"bladeCurvature"));
    CHECK(!has(panel,"focalLength") && !has(panel,"lensSize"));
    auto set=[&](const char *key,const char *value){ return editPhysical(doc,i,key,value,dir); };
    CHECK(!set("stopDiameterMM","3.000") && !set("pixelFilter","\"box\"") && !doc.canUndo());
    for (auto x:{"0","-2","nan","1 2","0.03"}) reject(doc,[&]{ set("focusDistance",x); });
    for (auto x:{"1","2","3.5","65"}) reject(doc,[&]{ set("apertureBlades",x); });
    reject(doc,[&]{ set("stopZMM","3.3"); }); // Inside glass.
    reject(doc,[&]{ set("sensorGain","0"); });
    reject(doc,[&]{ set("focalLength","3"); });
    reject(doc,[&]{ set("pupilSampling","\"other\""); });
    CHECK(set("pupilSampling","\"full\""));
    reject(doc,[&]{ set("stopZMM","0"); }); // Full pupil needs an internal stop.
    CHECK(doc.undo() && doc.serialize()==original);
    CHECK(set("stopZMM","0") && !has(cameraControls(doc),"pupilSampling"));
    CHECK(doc.undo() && doc.serialize()==original);
    CHECK(set("stopDiameterMM","4.2") && doc.nodes()[i].get("sensorGain")=="385");
    CHECK(doc.undo() && doc.serialize()==original);

    // Use the same off-axis pixel as the source-triangle test. Picking must
    // only change focus, never the saved camera pose, iris, gain or material.
    const auto view=Camera::from(doc.nodes()[i],dir);
    const auto scene=items(doc,dir);
    const auto venus=find(doc,"venus");
    const auto mesh=std::find_if(scene.begin(),scene.end(),[&](const Item &m){ return m.node==venus; });
    CHECK(mesh!=scene.end());
    const auto hit=focusHit(view,415.5/640,215.5/360,*mesh);
    CHECK(hit && focusSurface(doc,*hit,dir));
    const auto depth=(*hit-view.eye()).dot(view.forward);
    CHECK(std::abs(number(doc.nodes()[i],"focusDistance")-depth)<1e-12);
    CHECK(std::abs(depth-(*hit-view.eye()).length())>.01);
    CHECK(!focusSurface(doc,*hit,dir));
    reject(doc,[&]{ focusSurface(doc,view.eye()-view.forward,dir); });
    const auto edited=doc.serialize();
    auto expected=Document::parse(original);
    CHECK(expected.set(i,"focusDistance",doc.nodes()[i].get("focusDistance")));
    CHECK(edited==expected.serialize());
    CHECK(doc.undo() && doc.serialize()==original && !doc.canUndo());
    CHECK(doc.redo() && doc.serialize()==edited);

    const auto second=doc.duplicate(i);
    CHECK(activeCamera(doc)==second);
    reject(doc,[&]{ set("stopDiameterMM","4.2"); });
    doc.set(second,"active","\"false\"");
    CHECK(activeCamera(doc)==i);
    doc.set(i,"active","\"false\"");
    reject(doc,[&]{ cameraControls(doc); });
    reject(doc,[&]{ focusSurface(doc,*hit,dir); });
}

void materials(const fs::path &dir) {
    auto doc=load(dir/"court.vx");
    const auto original=doc.serialize();
    const auto venus=find(doc,"venus"), stair=find(doc,"stair"), sand=find(doc,"sand");
    const auto metal=materialControls(doc,{venus}), stone=materialControls(doc,{sand});
    CHECK(metal.index==find(doc,"copper") && !metal.localCopy && has(metal,"conductor"));
    CHECK(has(metal,"copperPatina") && !has(metal,"textureFilter"));
    CHECK(stone.index==find(doc,"quartz") && has(stone,"sandGrainSize") && !has(stone,"metallic"));
    CHECK(materialControls(doc,{metal.index}).index==metal.index);
    reject(doc,[&]{ materialControls(doc,{}); });
    reject(doc,[&]{ materialControls(doc,{venus,stair}); });
    reject(doc,[&]{ materialControls(doc,{activeCamera(doc)}); });
    reject(doc,[&]{ editPhysical(doc,stone.index,"metallic","0.7",dir); });
    reject(doc,[&]{ editPhysical(doc,metal.index,"conductor","\"silver\"",dir); });
    auto copper=[&](const char *key,const char *value){return editPhysical(doc,metal.index,key,value,dir);};
    CHECK(!copper("roughness","0.330") && !copper("anisotropy","0.0") && !doc.canUndo());
    for (auto x:{"-0.1","1.001","1,2","infinity"}) reject(doc,[&]{ copper("roughness",x); });
    CHECK(copper("copperPatina","0.2") && !has(materialControls(doc,{venus}),"conductor"));
    reject(doc,[&]{ copper("conductor","\"gold\""); });
    CHECK(doc.undo() && doc.serialize()==original);

    const auto gallery=find(doc,"gallery"), piers=find(doc,"piers");
    const auto cement=materialControls(doc,{gallery,stair});
    CHECK(!has(cement,"color") && has(cement,"albedoColor"));
    const auto wall=materialControls(doc,{gallery});
    CHECK(wall.fields.front().target==gallery && wall.fields.front().key=="color");
    for (auto x:{"2 3","-1 0 0","0 nan 255","0 1 256","0 1 2 3"})
        reject(doc,[&]{ editPhysical(doc,gallery,"color",x,dir); });
    CHECK(editPhysical(doc,gallery,"color","42 43.4 41",dir));
    CHECK(doc.nodes()[stair].get("color")=="121 117 107");
    CHECK(doc.nodes()[cement.index].get("albedoColor")=="34 36 35");
    CHECK(doc.undo() && doc.serialize()==original);
    CHECK(editPhysical(doc,cement.index,"albedoColor","18 22 20",dir));
    CHECK(doc.nodes()[gallery].get("color")=="102 102 98");
    CHECK(doc.undo() && doc.serialize()==original);
    for (auto x:{"0","5.2","9"}) reject(doc,[&]{ editPhysical(doc,cement.index,"albedoOctaves",x,dir); });
    reject(doc,[&]{ editPhysical(doc,cement.index,"albedoSeed","4294967296",dir); });
    CHECK(editPhysical(doc,cement.index,"albedoOctaves","8",dir));
    CHECK(editPhysical(doc,cement.index,"albedoSeed","4294967295",dir));
    CHECK(doc.undo() && doc.undo() && doc.serialize()==original);
    CHECK(cement.index==find(doc,"cement") && has(cement,"textureFilter") && cement.localCopy);
    CHECK(!materialControls(doc,{gallery,piers,stair}).localCopy);
    CHECK(editPhysical(doc,cement.index,"roughness","0.45123456789123456",dir));
    CHECK(doc.nodes()[materialControls(doc,{piers}).index].get("roughness")=="0.45123456789123456");
    CHECK(doc.undo() && doc.serialize()==original);
    CHECK(editPhysical(doc,stone.index,"sandQuartzFraction","0.65",dir));
    CHECK(doc.nodes()[stone.index].get("sandGrainSize")=="0.0021");
    CHECK(doc.undo() && doc.serialize()==original);

    const auto wax=doc.append("node\n{\nname = \"wax\"\ntype = \"vxShader\"\nbrdf = \"ggx\"\n"
                              "subsurfaceMeanFreePath = 0.08\nroughBoundary = 1\nsubsurfaceSandReturn = 1\n}");
    const auto controls=materialControls(doc,{wax});
    CHECK(has(controls,"subsurfaceAnisotropy") && !has(controls,"metallic"));
    reject(doc,[&]{ editPhysical(doc,wax,"roughBoundary","0",dir); });
    reject(doc,[&]{ editPhysical(doc,wax,"subsurfaceAnisotropy","1",dir); });
    CHECK(editPhysical(doc,wax,"subsurfaceAnisotropy","-0.25",dir));
}

void courtStudies(const fs::path &dir) {
    const auto reference=load(dir/"court.vx");
    for (auto filename:{"formwork.vx","relics.vx"}) {
        auto doc=load(dir/filename);
        for (const auto &link:NodeGraph(doc).links) CHECK(link.issue.empty());
        for (auto name:{"persp","sand","venus","sky","sunlight","settings"}) {
            const auto &a=reference.nodes()[find(reference,name)];
            const auto &b=doc.nodes()[find(doc,name)];
            CHECK(a.type==b.type && a.fields.size()==b.fields.size());
            for (const auto &f:a.fields) CHECK(b.get(f.key)==f.value);
        }
        const auto meshes=items(doc,dir);
        const bool gold=std::string(filename)=="relics.vx";
        CHECK(meshes.size()==items(reference,dir).size()+35+1+(gold?2:0));
        for (const auto &item:meshes) CHECK(fs::is_regular_file(item.path));
        auto wall=materialControls(doc,{find(doc,"bay_0_tier_1")});
        CHECK(wall.localCopy && wall.fields.front().label=="Inherited RGB");
        if (!gold) continue;
        CHECK(doc.nodes()[find(doc,"piers")].get("shader")=="\"pour_0\"");
        CHECK(doc.nodes()[wall.index].get("albedoOctaves")=="7");
        CHECK(doc.nodes()[find(doc,"stair")].get("shader")=="\"cement\"");
        const auto head=find(doc,"juno"),dogs=find(doc,"dancing_dogs");
        auto pair=materialControls(doc,{head,dogs});
        CHECK(doc.nodes()[pair.index].get("conductor")=="\"gold\"");
        CHECK(materialControls(doc,{head}).localCopy && !pair.localCopy);
        const auto view=Camera::from(doc.nodes()[activeCamera(doc)],dir);
        for (auto &mesh:meshes) {
            if (mesh.node!=head && mesh.node!=dogs) continue;
            const double x=mesh.node==head?123.5:529.5, y=mesh.node==head?222.5:271.5;
            auto hit=focusHit(view,x/640,1-y/360,mesh);
            CHECK(hit && focusSurface(doc,*hit,dir));
            CHECK(doc.undo());
        }
    }
}

void focusComparison(const fs::path &dir,const std::string &study) {
    auto near=load(dir/(study+"-juno.vx")),far=load(dir/(study+"-venus.vx"));
    const auto camera=activeCamera(far);
    CHECK(near.set(camera,"focusDistance",far.nodes()[camera].get("focusDistance")));
    CHECK(near.serialize()==far.serialize());
    CHECK(near.undo());
    // Both marks came from the same 640x360 scouting view, before the lens
    // breathed. Reconstruct its first-order projection, then pick each scan.
    const bool scope=study=="scope";
    auto scout=scope?load(dir/"timber-venus.vx"):far;
    const auto reference=load(dir/"relics.vx");
    scout.set(camera,"focusDistance",reference.nodes()[activeCamera(reference)].get("focusDistance"));
    const auto view=Camera::from(scout.nodes()[camera],dir);
    const auto scene=items(scout,dir);
    for (const auto &item:scene) CHECK(fs::is_regular_file(item.path));
    const bool timber=study=="timber" || scope;
    CHECK(scene.size()==items(reference,dir).size()+(timber?3:1));
    if (timber) {
        CHECK(materialControls(scout,{find(scout,"wall_gesture")}).title=="limewash");
        CHECK(materialControls(scout,{find(scout,"timber_roof")}).title=="weathered_oak");
        CHECK(has(materialControls(scout,{find(scout,"sand")}),"textureFilter"));
        CHECK(scout.nodes()[find(scout,"gallery")].get("filePath")=="\"timber-shell.ply\"");
    }
    for (const auto &link:NodeGraph(scout).links) CHECK(link.issue.empty());
    for (bool head:{true,false}) {
        const auto index=find(scout,head?"juno":"venus");
        const auto obj=std::find_if(scene.begin(),scene.end(),[&](const auto &m){return m.node==index;});
        CHECK(obj!=scene.end());
        auto hit=focusHit(view,(head?113.5:379.5)/640,1-(head?250.5:111.5)/360,*obj);
        // Start from the other focus so each pick must create an edit.
        auto target=head?far:near;
        CHECK(hit && focusSurface(target,*hit,dir));
        double authored=number((head?near:far).nodes()[camera],"focusDistance");
        CHECK(std::abs(number(target.nodes()[camera],"focusDistance")-authored)<1e-10);
        CHECK(target.undo());
    }
}

void instances(const fs::path &path) {
    auto doc=load(path);
    const auto original=doc.serialize();
    const auto a=find(doc,"venus_instance"), b=find(doc,"venus_proto_instance");
    const auto base=find(doc,"copper"), cement=find(doc,"cement");
    const auto pair=materialControls(doc,{a,b});
    CHECK(!editPhysical(doc,a,"color","37.0 61 51",path.parent_path()));
    CHECK(doc.serialize()==original);
    CHECK(editPhysical(doc,a,"color","126 119 115",path.parent_path()));
    CHECK(materialControls(doc,{b}).fields.front().value=="37 61 51");
    CHECK(materialControls(doc,{a}).fields.front().value=="126 119 115");
    CHECK(doc.undo() && doc.serialize()==original);
    CHECK(pair.index==base && pair.localCopy);
    CHECK(applyRoughness(doc,{a,b},number(doc.nodes()[base],"roughness"),true));
    const auto local=materialControls(doc,{a,b});
    CHECK(local.index!=base && !local.localCopy);
    CHECK(editPhysical(doc,local.index,"roughness","0.63",path.parent_path()));
    CHECK(doc.nodes()[base].get("roughness")=="0.33" && doc.nodes()[local.index].get("roughness")=="0.63");
    CHECK(doc.undo() && doc.undo() && doc.serialize()==original);
    CHECK(connectNode(doc,a,"shader",cement));
    CHECK(materialControls(doc,{a}).index==cement && materialControls(doc,{b}).index==base);
    reject(doc,[&]{ materialControls(doc,{a,b}); });
    CHECK(inheritShader(doc,a) && materialControls(doc,{a,b}).index==base);
}
}

int main(int argc,char **argv) {
    const fs::path root=argc>1?argv[1]:"..";
    const auto dir=root/"scenes/brutalist";
    camera(dir);
    materials(dir);
    courtStudies(dir);
    focusComparison(dir,"gold");
    focusComparison(dir,"timber");
    focusComparison(dir,"scope");
    instances(root/"editor/examples/Copper-Court.vx");
    std::cout<<"Sun Court focus and physical controls, shared and local materials, overrides and undo passed\n";
}
