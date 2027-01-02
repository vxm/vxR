#include "RenderLayers.h"
#include <fstream>
#include <iostream>
#include <random>

namespace fs=std::filesystem;
using namespace studio;

namespace {
void check(bool condition,const char *why) {
    if (!condition) throw std::runtime_error(why);
}

struct Temp {
    fs::path dir=fs::temp_directory_path()/("vxr_layers_"+std::to_string(std::random_device{}()));
    Temp() { check(fs::create_directory(dir),"Cannot create temporary directory"); }
    ~Temp() { std::error_code ec; fs::remove_all(dir,ec); }
};
}

int main() {
    Temp t;
    const auto a=t.dir/"test.0.1.npy", b=t.dir/"test.0.2.npy";
    check(layerPath(a,"")==a && layerPath(b,"engraving")==t.dir/"test.0.2.engraving.npy","Dotted stem");
    for (auto invalid:{"../volume","specular.npy","Beauty","reconstruction"}) {
        try { layerPath(a,invalid); }
        catch (const std::invalid_argument &) { continue; }
        throw std::runtime_error("Accepted noncanonical suffix");
    }
    check(commonLayers(a,b).empty(),"Missing paths");
    for (auto path:{a,b,layerPath(a,"diffuse"),layerPath(a,"engraving"),layerPath(b,"volume"),
                   layerPath(a,"reconstructed"),layerPath(b,"reconstructed"),layerPath(b,"engraving")})
        check(bool(std::ofstream(path)<<"test"),"Cannot write fixture");
    fs::create_directory(layerPath(b,"diffuse"));
    using List=std::vector<std::string>;
    check(commonLayers(a,a)==List{"diffuse","engraving","reconstructed"},"Single view");
    check(commonLayers(a,b)==List{"engraving","reconstructed"} && commonLayers(b,a)==commonLayers(a,b),
          "Expected ordered intersection of regular files");
    check(commonLayers(a,a/"invalid.npy").empty(),"Non-directory parent");
    std::cout<<"Layer discovery and suffix validation passed.\n";
}
