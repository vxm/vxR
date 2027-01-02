#include "PhysicalControls.h"
#include "ABMaterial.h"
#include "FocusDistance.h"
#include "NodeGraph.h"

#include <algorithm>
#include <charconv>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace studio {
namespace {
using Fields=std::vector<Control>;
using Indices=std::vector<std::size_t>;
constexpr auto inf=std::numeric_limits<double>::infinity();

bool supportsFocus(const std::string &lens) {
    return lens.empty() || lens=="spherical" || lens=="triplet" || lens=="anamorphic";
}

std::string decimal(double x) {
    char text[64];
    auto result=std::to_chars(text,text+sizeof text,x);
    if (result.ec!=std::errc{}) throw std::runtime_error("Cannot format value.");
    return {text,result.ptr};
}

Fields controls(const Node &n) {
    Fields fields;
    std::string group;
    auto add=[&](const char *key,const char *label,const char *fallback,double low=0,double high=inf) {
        fields.push_back({group,key,label,n.get(key,fallback),low,high,{}});
    };
    auto choice=[&](const char *key,const char *label,const char *fallback,std::vector<std::string> values) {
        add(key,label,fallback);
        fields.back().choices=std::move(values);
    };
    auto unit=[&](const char *key,const char *label,const char *fallback="0") { add(key,label,fallback,0,1); };
    auto integer=[&](const char *key,const char *label,const char *fallback,double low,double high) {
        add(key,label,fallback,low,high);
        fields.back().integer=true;
    };
    auto pigment=[&](const char *key,const char *label) {
        if (n.get(key).empty()) return;
        add(key,label,"");
        fields.back().rgb=true;
    };
    if (n.type=="vxCamera") {
        const auto lens=unquote(n.get("lensModel"));
        group="Focus";
        if (supportsFocus(lens))
            add("focusDistance","Distance · scene units","8");
        if (lens=="anamorphic") add("anamorphicScale","Prescription scale","1");
        if (lens.empty()) {
            group="Lens";
            add("focalLength","Focal length","2.58");
            add("lensSize","Pupil radius · units","0");
            choice("thinLens","Thin lens","0",{"0","1"});
        } else {
            const bool specialty=lens!="spherical" && lens!="triplet";
            group="Iris";
            add("stopDiameterMM","Diameter · mm",lens=="probe"?"1.4":"3");
            integer("apertureBlades","Blades · 0 for circle","7",0,64);
            add("bladeRotation","Rotation · degrees","0",-inf);
            unit("bladeCurvature","Blade curvature");
            if (!specialty) {
                add("stopZMM","Stop position · mm","0");
                if (number(n,"stopZMM")!=0)
                    choice("pupilSampling","Pupil sampling","\"guided\"",{"\"guided\"","\"full\""});
            } else choice("lensGhosts","Lens ghosts","0",{"0","1"});
            group="Sensor";
            add("sensorWidthMM","Width · mm",specialty?(lens=="probe"?"6":"24"):"46.22");
            add("sensorGain","Gain",specialty?(lens=="probe"?"4500":lens=="anamorphic"?"545":"423"):"423.35");
            add("lensMmPerUnit","mm per scene unit","85");
        }
        choice("pixelFilter","Pixel filter","\"legacy\"",{"\"legacy\"","\"box\""});
    } else if (n.type=="vxShader") {
        const auto model=unquote(n.get("brdf")),conductor=unquote(n.get("conductor"));
        const bool sand=number(n,"sandGrainSize")>0;
        const bool sss=number(n,"subsurfaceMeanFreePath")>0;
        const bool mineral=!n.get("sandOptics").empty() || !n.get("subsurfaceOptics").empty();
        const bool ggx=model=="ggx" || model=="GGX" || (model.empty() &&
            (!n.get("roughness").empty() || !n.get("metallic").empty() || !conductor.empty() ||
             sand || sss || mineral || !n.get("anisotropy").empty() || !n.get("roughnessMap").empty()));
        group=ggx?"GGX surface":"Legacy shader";
        if (!ggx) {
            pigment("diffuseColor","Diffuse RGB");
            if (!n.get("ior").empty()) add("ior","Interior IOR","1.5");
            if (!n.get("exteriorIor").empty()) add("exteriorIor","Exterior IOR","1");
            if (!n.get("diffuseCoeficent").empty()) unit("diffuseCoeficent","Diffuse");
            if (!n.get("reflectionCoefficent").empty()) unit("reflectionCoefficent","Reflection");
            if (!n.get("refractionCoefficent").empty()) unit("refractionCoefficent","Refraction");
            return fields;
        }
        if (!conductor.empty() && n.get("patinaSpectrum").empty() && !number(n,"copperPatina"))
            choice("conductor","Measured metal",n.get("conductor").c_str(),{"\"copper\"","\"bronze\"","\"gold\""});
        unit("roughness","Roughness","0.5");
        if (!sand && !sss && !mineral) unit("metallic","Metallic",conductor.empty()?"0":"1");
        if (!mineral) add("ior","Dielectric IOR","1.5",1);
        choice("multipleScattering","Multiple scattering","0",{"0","1"});
        add("anisotropy","Anisotropy","0",-1,1);
        add("anisotropyRotation","Orientation · degrees","0",-inf);
        add("diffuseSigma","Diffuse σ · rad","0",0,std::acos(-1.)/2.);
        if (conductor=="copper") unit("copperPatina","Patina");
        if (sand) {
            group="Quartz sand";
            add("sandGrainSize","Grain spacing · units","0");
            unit("sandQuartzFraction","Quartz fraction","0.38");
            unit("sandRelief","Relief","0.32");
        }
        if (sss) {
            group="Subsurface";
            add("subsurfaceMeanFreePath","Mean free path · units","0");
            add("subsurfaceAnisotropy","Phase asymmetry","0",-1,1);
            unit("subsurfaceDensityVariation","Density variation");
            choice("roughBoundary","Rough boundary","0",{"0","1"});
            pigment("subsurfaceVeinColor","Vein RGB");
        }
        group="Pigment · fractal noise";
        unit("albedoVariation","Albedo variation");
        pigment("albedoColor","Albedo RGB");
        add("albedoScale","Scale · units","0.1");
        integer("albedoOctaves","Octaves","4",1,8);
        integer("albedoSeed","Seed","0",0,4294967295.);
        group="Surface variation";
        unit("roughnessVariation","Roughness variation");
        add("roughnessScale","Roughness scale","0.1");
        unit("bumpStrength","Micro-bump");
        add("bumpScale","Bump scale","0.025");
        unit("curvatureStrength","Curvature wear");
        add("curvatureScale","Wear scale","0.02");
        pigment("edgeColor","Edge RGB");
        pigment("cavityColor","Cavity RGB");
        if (!n.get("albedoMap").empty() || !n.get("roughnessMap").empty())
            choice("textureFilter","Texture filter","\"bilinear\"",
                   {"\"bilinear\"","\"trilinear\"","\"anisotropic\""});
    }
    return fields;
}
}

std::size_t activeCamera(const Document &doc) {
    // Scene::buildCameras retains the last enabled camera.
    for (size_t i=doc.nodes().size();i-->0;)
        if (doc.nodes()[i].active() && doc.nodes()[i].type=="vxCamera") return i;
    throw std::invalid_argument("This scene has no active camera.");
}

PhysicalControls cameraControls(const Document &doc) {
    const auto index=activeCamera(doc);
    const auto &n=doc.nodes()[index];
    const auto lens=unquote(n.get("lensModel"));
    std::string detail=lens.empty()?(number(n,"thinLens")?"Thin lens":"Legacy camera"):lens;
    if (!n.get("lensFile").empty()) detail+="  ·  "+std::filesystem::path(unquote(n.get("lensFile"))).filename().string();
    return {index,n.name,detail,controls(n),supportsFocus(lens)};
}

PhysicalControls materialControls(const Document &doc,const Indices &selection) {
    if (selection.empty()) throw std::invalid_argument("Select a surface or shader to see its material.");
    const NodeGraph graph(doc);
    auto input=[&](size_t index,const std::string &key) -> std::optional<size_t> {
        for (auto i:graph.inputs.at(index)) if (graph.links[i].key==key) return graph.links[i].provider;
        return {};
    };
    auto uses=[&](size_t i) -> std::optional<size_t> {
        const auto &node=doc.nodes().at(i);
        if (!node.active()) return {};
        if (node.type=="vxInstance" && node.get("shader").empty()) {
            const auto src=input(i,"source");
            if (!src) return {};
            i=*src;
        }
        return input(i,"shader");
    };
    const auto first=selection.front();
    const bool direct=doc.nodes().at(first).type=="vxShader";
    const auto target=direct?std::optional<size_t>{first}:uses(first);
    if (!target) throw std::invalid_argument("Select a surface with a valid shader or choose a shader node.");
    for (auto i:selection) if (i!=first && uses(i)!=target)
        throw std::invalid_argument("The selection uses different materials. Choose one surface.");
    const auto &n=doc.nodes()[*target];
    size_t count=0;
    for (size_t i=0;i<doc.nodes().size();++i) if (uses(i)==target) ++count;
    auto detail=unquote(n.get("conductor",n.get("brdf","\"Shader\"")));
    detail+="  ·  "+std::to_string(count)+" active link"+(count==1?"":"s");
    bool local=false;
    if (!direct && count>selection.size()) {
        try { local=inspectMaterial(doc,selection).shader==*target; }
        catch (const std::runtime_error &) {} // Some bindings must stay shared.
    }
    auto fields=controls(n);
    if (!direct && selection.size()==1) {
        const auto &object=doc.nodes()[first];
        auto rgb=object.get("color");
        const bool inherited=object.type=="vxInstance" && rgb.empty();
        if (inherited) {
            if (auto src=input(first,"source")) rgb=doc.nodes()[*src].get("color");
        }
        if (!rgb.empty()) fields.insert(fields.begin(),Control{"Object · "+object.name,"color",
            inherited?"Inherited RGB":"Base RGB",rgb,0,inf,{},true,first});
    }
    return {*target,n.name,detail,std::move(fields),false,local};
}

bool editPhysical(Document &doc,size_t i,const std::string &key,const std::string &value,
                  const std::filesystem::path &dir) {
    const auto &node=doc.nodes().at(i);
    if (node.type=="vxCamera" && i!=activeCamera(doc))
        throw std::invalid_argument("The active camera has changed.");
    const auto list=key=="color"?materialControls(doc,{i}).fields:controls(node);
    auto field=std::find_if(list.begin(),list.end(),[&](const Control &c){return c.key==key;});
    if (field==list.end()) throw std::invalid_argument("That control is unavailable on this node.");
    doc.validate(i,key,value);
    if (field->rgb) {
        std::istringstream values(value),before(field->value);
        values.imbue(std::locale::classic());
        before.imbue(std::locale::classic());
        bool same=true;
        for (unsigned c=0;c<3;++c) {
            double x,old;
            if (!(values>>x) || !(x>=0 && x<=255))
                throw std::invalid_argument("Enter three RGB values between 0 and 255.");
            if (!(before>>old) || old!=x) same=false;
        }
        if (!(values>>std::ws).eof()) throw std::invalid_argument("Enter exactly three RGB values.");
        if (same) return false; // Avoid silently overriding an inherited pigment.
    } else if (!field->choices.empty()) {
        if (std::find(field->choices.begin(),field->choices.end(),value)==field->choices.end())
            throw std::invalid_argument("Choose a supported value for "+key);
        if (key=="roughBoundary" && value=="0" && number(node,"subsurfaceSandReturn"))
            throw std::invalid_argument("The sand return model needs a rough boundary.");
    } else {
        double x;
        auto parsed=std::from_chars(value.data(),value.data()+value.size(),x);
        if (parsed.ec!=std::errc{} || parsed.ptr!=value.data()+value.size() || !std::isfinite(x))
            throw std::invalid_argument("Enter one finite decimal number.");
        const bool allowZero=std::isfinite(field->high) || field->low<0 || key=="lensSize" || key=="stopZMM";
        if (x<field->low || x>field->high || (!allowZero && x==0))
            throw std::invalid_argument("Value outside the range for "+field->label);
        if (field->integer && x!=std::floor(x))
            throw std::invalid_argument("Enter a whole number for "+field->label);
        if (key=="apertureBlades" && (x==1 || x==2))
            throw std::invalid_argument("Use 0 for a circle or 3 to 64 blades.");
        if (key=="subsurfaceAnisotropy" && std::abs(x)>=1)
            throw std::invalid_argument("Phase asymmetry must be strictly between −1 and 1.");
        if (key=="sandGrainSize" && number(node,"sandGrainRadius")>.7*x)
            throw std::invalid_argument("Grain radius cannot exceed 70% of spacing.");
        double current;
        const auto end=field->value.data()+field->value.size();
        auto old=std::from_chars(field->value.data(),end,current);
        if (old.ec==std::errc{} && old.ptr==end && x==current) return false;
    }
    if (value==field->value) return false;
    if (node.type=="vxCamera" && cameraControls(doc).pick) {
        Node proposed=node;
        proposed.fields.erase(std::remove_if(proposed.fields.begin(),proposed.fields.end(),
            [&](const auto &f){return f.key==key;}),proposed.fields.end());
        proposed.fields.push_back({key,value});
        validateFocusDistance(proposed,number(proposed,"focusDistance",8),dir);
    }
    return doc.set(i,key,value);
}

bool focusSurface(Document &doc,Vec world,const std::filesystem::path &directory) {
    const auto i=activeCamera(doc);
    const auto distance=focusDistance(doc.nodes()[i],world,directory);
    return editPhysical(doc,i,"focusDistance",decimal(distance),directory);
}
} // namespace studio
