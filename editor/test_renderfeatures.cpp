#include "RenderFeatures.h"
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <unordered_set>

using namespace studio;
namespace fs=std::filesystem;

namespace {
using Groups=std::vector<RenderFeature>;

void check(bool ok,const char *why) {
    if (!ok) throw std::runtime_error(why);
}

const std::vector<std::size_t> &indices(const Groups &groups,const char *title) {
    static const std::vector<std::size_t> empty;
    for (const auto &g:groups) if (g.title==title) return g.nodes;
    return empty;
}

Document read(const fs::path &path) {
    std::ifstream in(path);
    check(bool(in),"Missing test scene");
    return Document::parse({std::istreambuf_iterator<char>(in),{}});
}

Groups indexScene(const Document &doc) {
    auto groups=renderFeatures(doc);
    std::unordered_set<std::string> seen;
    for (const auto &g:groups) {
        check(seen.insert(g.title).second,"Duplicate feature");
        check(!g.nodes.empty() && g.nodes.back()<doc.nodes().size(),"Empty group or invalid target");
        check(std::adjacent_find(g.nodes.begin(),g.nodes.end(),std::greater_equal<>())==g.nodes.end(),
              "Duplicate or out-of-order node");
    }
    return groups;
}
}

int main(int argc,char **argv) {
    const fs::path root=argc>1?argv[1]:"..";
    const auto court=read(root/"scenes/brutalist/court.vx");
    const auto setup=indexScene(court);
    auto unique=[&](const char *title,const char *expected) {
        const auto &nodes=indices(setup,title);
        check(nodes.size()==1 && court.nodes()[nodes.front()].name==expected,title);
    };
    unique("Camera & lenses","persp");
    unique("Render settings","settings");
    unique("Texture maps","cement");
    unique("Conductors & metallic","copper");
    unique("Sand & quartz","quartz");
    unique("Height fields","sand");
    check(indices(setup,"Dome & images").size()==2 && indices(setup,"Lights").empty(),"HDR lighting");

    const auto garden=read(root/"scenes/garden_glass/quartz-triplet.vx");
    const auto features=indexScene(garden);
    check(indices(features,"Voxels & carving").size()==6,"Tiger, two mesh inputs and three cuts");
    check(indices(features,"Glass engraving").size()==3,"Both engraved clouds and the microfracture shader");
    check(indices(features,"Instances").size()>20000,"Large instance list truncated");
    for (const auto *group:{"GGX","Subsurface scattering","Glass & refraction","Anisotropy","Mesh prototypes"})
        check(!indices(features,group).empty(),group);

    Document doc;
    check(indexScene(doc).empty(),"Phantom features on blank document");
    auto add=[&](std::string name,std::string type,std::string fields) {
        return doc.append("node\n{\nname = \""+name+"\"\ntype = \""+type+"\"\n"+fields+"\n}");
    };
    add("glass","vxShader","ior = 1.5\nrefractionCoefficent = 0\nsscCoefficent = 0\nmicrofracture = 0");
    auto metal=add("model","vxShader","conductor = \"gold\"\nmetallic = 1\nanisotropy = -0.5");
    add("ambient","vxAmbientLight","active = \"false\"");
    add("source","vxGeometry","emission = 2 1 1");
    add("mist","vxVolume","active = \"false\"");
    add("air","vxHeatedAir","active = \"false\"");
    const auto before=doc.serialize();
    const auto groups=indexScene(doc);
    check(indices(groups,"GGX")==std::vector<std::size_t>{metal},"Implicit shader model");
    for (const auto *group:{"Conductors & metallic","Anisotropy","Lights","Mesh emission","Fog & volumes","Heated air"})
        check(indices(groups,group).size()==1,group);
    for (const auto *group:{"Glass engraving","Glass & refraction","Subsurface scattering"})
        check(indices(groups,group).empty(),group);
    check(doc.serialize()==before && doc.undo() && indices(indexScene(doc),"Heated air").empty(),"Stale index after undo");
    std::cout<<"Render navigation passed for Sun Court, Garden and inactive or absent controls.\n";
}
