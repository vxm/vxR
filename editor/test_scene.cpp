#include "Scene.h"
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace studio;
namespace fs=std::filesystem;
void check(bool condition,const char *why) {
    if (!condition) throw std::runtime_error(why);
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
}
)";
    auto copy=Document::parse(copyInDirectory(Document::parse(fixture),dir,root/"editor"));
    check(copy.nodes()[0].get("albedoMap")=="\"../scenes/brutalist/cast.ppm\"" &&
        copy.nodes()[0].get("roughnessMap")==copy.nodes()[0].get("albedoMap") &&
        copy.serialize().find("# reference \"cast.ppm\"")!=std::string::npos,"Path rebasing");
    auto rebased=Document::parse(copyInDirectory(doc,dir,root/"editor"));
    auto other=items(rebased,root/"editor");
    for (size_t i=0;i<scene.size();++i)
        check(other.at(i).key==scene[i].key,"Asset changed on save");
    std::cout<<"Scene tests passed\n";
}
