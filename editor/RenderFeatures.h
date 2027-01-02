#pragma once

#include "Document.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <initializer_list>
#include <string_view>

namespace studio {

struct RenderFeature {
    std::string title;
    std::vector<std::size_t> nodes;
};

// Index the editable controls in this document, including disabled nodes.
// This is independent of asset availability and of the OpenGL proxy geometry.
inline std::vector<RenderFeature> renderFeatures(const Document &doc) {
    const auto &nodes=doc.nodes();
    std::vector<RenderFeature> result;
    auto group=[&](const char *title,auto match) {
        RenderFeature feature{title,{}};
        for (std::size_t i=0;i<nodes.size();++i)
            if (match(nodes[i])) feature.nodes.push_back(i);
        if (!feature.nodes.empty()) result.push_back(std::move(feature));
    };
    auto types=[&](const char *title,std::initializer_list<std::string_view> list) {
        group(title,[&](const Node &n){ return std::find(list.begin(),list.end(),n.type)!=list.end(); });
    };
    auto number=[](const Node &n,const char *key) {
        const auto raw=n.get(key);
        char *end=nullptr;
        const auto x=std::strtod(raw.c_str(),&end);
        return end==raw.c_str()+raw.size() && std::isfinite(x)?x:0.;
    };
    types("Camera & lenses",{"vxCamera"});
    types("Render settings",{"vxRenderSettings"});
    types("Clock & dolly",{"vxClock"});
    types("Dome & images",{"vxDome","vxImage","vxIBLight"});
    types("Lights",{"vxDirectLight","vxAmbientLight","vxPointLight","vxSphereLight",
                    "vxSunLight","vxAreaLight","vxSpotLight"});
    group("Mesh emission",[](const Node &n){ return n.type=="vxGeometry" && !n.get("emission").empty(); });
    types("Fog & volumes",{"vxVolume"});
    types("Heated air",{"vxHeatedAir"});
    types("Shaders",{"vxShader"});
    group("GGX",[](const Node &n){
        if (n.type!="vxShader") return false;
        const auto brdf=n.get("brdf");
        if (!brdf.empty()) return brdf=="\"ggx\"" || brdf=="\"GGX\"";
        // Common implicit GGX controls in readGgx. An IOR alone
        // is also used by legacy glass and cannot identify GGX.
        for (const auto *key:{"roughness","metallic","conductor","anisotropy","subsurfaceMeanFreePath",
                              "subsurfaceOptics","sandGrainSize","albedoMap","roughnessMap","bumpStrength",
                              "diffuseSigma","albedoVariation","curvatureStrength","roughnessVariation"})
            if (!n.get(key).empty()) return true;
        return false;
    });
    group("Conductors & metallic",[&](const Node &n){
        return n.type=="vxShader" && (!n.get("conductor").empty() || number(n,"metallic")>0);
    });
    group("Anisotropy",[&](const Node &n){ return n.type=="vxShader" && number(n,"anisotropy")!=0; });
    group("Subsurface scattering",[&](const Node &n){
        return n.type=="vxShader" && (number(n,"subsurfaceMeanFreePath")>0 ||
               !n.get("subsurfaceOptics").empty() || number(n,"sscCoefficent")>0);
    });
    group("Glass & refraction",[&](const Node &n){
        return (n.type=="vxShader" && number(n,"refractionCoefficent")>0) ||
               ((n.type=="vxSphere" || n.type=="vxGeometry") && !n.get("glassAbsorption").empty());
    });
    group("Glass engraving",[&](const Node &n){
        return n.type=="vxFractureCloud" || (n.type=="vxShader" && number(n,"microfracture")==1);
    });
    group("Sand & quartz",[&](const Node &n){
        return n.type=="vxShader" && (number(n,"sandGrainSize")>0 || !n.get("subsurfaceOptics").empty());
    });
    group("Texture maps",[](const Node &n){
        return n.type=="vxShader" && (!n.get("albedoMap").empty() || !n.get("roughnessMap").empty());
    });
    group("Surface variation",[&](const Node &n){
        return n.type=="vxShader" && (number(n,"albedoVariation")>0 || number(n,"roughnessVariation")>0 ||
               number(n,"bumpStrength")>0 || number(n,"curvatureStrength")>0 || number(n,"copperPatina")>0);
    });
    types("Voxels & carving",{"vxGrid","vxGridCut","vxGridGeometry","vxFractal"});
    types("Height fields",{"vxHeightField"});
    group("Mesh prototypes",[&](const Node &n){ return n.type=="vxGeometry" && number(n,"prototype")==1; });
    types("Instances",{"vxInstance"});
    return result;
}

} // namespace studio
