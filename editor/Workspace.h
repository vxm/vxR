#pragma once

#include "Document.h"
#include <array>
#include <stdexcept>
#include <string_view>
#include <unordered_set>

namespace studio {
enum class Workspace { scene, shaders, nodes, render, crowds, agents };
inline constexpr int inspectorFor(Workspace workspace) {
    return workspace==Workspace::shaders?2:workspace==Workspace::render?1:0;
}
inline constexpr std::array workspaceNames={"Scene","Shaders","Nodes","Render","Crowds","Agents"};
enum class Scope { all, shapes, instances, shaders, light, camera, environment };
inline constexpr std::array scopeNames={"All nodes","Geometry","Instances","Shaders","Lights & images",
                                       "Camera & settings","Atmosphere"};
inline bool matchesScope(const Node &node,Scope scope) {
    const auto &t=node.type;
    switch (scope) {
        case Scope::all: return true;
        case Scope::shapes:
            return t=="vxGeometry" || t=="vxPlane" || t=="vxCylinder" || t=="vxSphere" ||
                   t=="vxHeightField" || t=="vxFractureCloud" || t=="vxFractal" || t.rfind("vxGrid",0)==0;
        case Scope::instances: return t=="vxInstance";
        case Scope::shaders: return t=="vxShader";
        case Scope::light: return t=="vxDome" || t=="vxImage" || t.find("Light")!=std::string::npos;
        case Scope::camera: return t=="vxCamera" || t=="vxRenderSettings" || t=="vxClock";
        case Scope::environment: return t=="vxVolume" || t=="vxHeatedAir";
    }
    return false;
}

struct SurfacePreset { const char *label, *name, *fields; };
inline constexpr SurfacePreset surfaces[]={
    {"Matte dielectric","matte","    ior = 1.47\n    roughness = 0.66\n    diffuseSigma = 0.32\n"},
    {"Satin copper","copper","    conductor = \"copper\"\n    metallic = 1\n    roughness = 0.28\n"},
    {"Patinated copper","patina","    conductor = \"copper\"\n    metallic = 0.82\n    roughness = 0.33\n"
        "    copperPatina = 0.625\n    patinaSpectrum = \"usgs\"\n    roughnessVariation = 0.16\n"
        "    roughnessScale = 0.085\n    roughnessSeed = 29\n"},
    {"Brushed bronze","bronze","    conductor = \"bronze\"\n    metallic = 1\n    roughness = 0.34\n    anisotropy = 0.52\n"},
    {"Polished gold","gold","    conductor = \"gold\"\n    metallic = 1\n    roughness = 0.16\n"},
    {"Quartz sand · metre scale","quartz","    ior = 1.542\n    roughness = 0.48\n    sandGrainSize = 0.00031\n"
        "    sandGrainRadius = 0.000155\n    sandQuartzFraction = 0.2\n    sandOptics = \"quartzQS550\"\n"
        "    sandStain = \"limonite\"\n    sandSurfaceTransport = 1\n    sandRelief = 0.385\n"}
};
inline std::string suggestion(const Document &doc,std::string base) {
    std::unordered_set<std::string_view> used;
    for (const auto &n:doc.nodes()) used.insert(n.name);
    auto name=base;
    for (unsigned i=2;used.count(name);++i) name=base+"_"+std::to_string(i);
    return name;
}
inline std::string shaderBlock(const std::string &name,std::size_t preset) {
    if (preset>=std::size(surfaces)) throw std::invalid_argument("Select a shader preset.");
    if (name.empty() || name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=std::string::npos)
        throw std::invalid_argument("Use letters, digits, underscores or hyphens in the shader name.");
    return "node\n{\nname = \""+name+"\"\ntype = \"vxShader\"\nactive = \"true\"\n"
           "    brdf = \"ggx\"\n    multipleScattering = 1\n"+surfaces[preset].fields+"}\n";
}
} // namespace studio
