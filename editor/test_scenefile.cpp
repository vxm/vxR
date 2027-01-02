#include "SceneFile.h"
#include "Document.h"

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

using namespace studio;
namespace {
void check(bool ok, const char *reason) {
    if (!ok) throw std::runtime_error(reason);
}

template<class F> void reject(F fn) {
    try { fn(); }
    catch (const std::invalid_argument &) { return; }
    throw std::runtime_error("An invalid Studio scene was accepted");
}

std::string roundTrip(const std::string &source) {
    const auto bytes=encodeSceneFile("Court.vxb",source);
    const auto text=decodeSceneFile("Court.VxB",bytes).serialize();
    check(text==source,"Source bytes changed");
    check(encodeSceneFile("Court.VXB",text)==bytes,"Inconsistent binary encoding");
    check(encodeSceneFile("Court.vx",text)==source,"ASCII export changed the source");
    check(decodeSceneFile("Court.vx",source).serialize()==source,"ASCII import changed the source");
    return bytes;
}
} // namespace

int main(int argc, char **argv) {
    constexpr char empty[]="#vxR scene\n#format ascii 1.0\n";
    // Independent v1 fixture. Pins byte order, version, CRCs and empty directory.
    constexpr char golden[]="VXRB\r\n\x1a\n\1\0\0\0\2\0\0\0"
        "TEXT\xd7\x7e\x01\x15\x1d\0\0\0\0\0\0\0"
        "#vxR scene\n#format ascii 1.0\n"
        "INDX\x69\xdf\x22\x65\x08\0\0\0\0\0\0\0"
        "\0\0\0\0\0\0\0\0";
    check(roundTrip(empty)==std::string(golden,sizeof(golden)-1),"VXB v1 fixture mismatch");

    const std::string text="#vxR scene\r\n#format ascii 1.0\r\n"
        "// vxRStudio.group v1 \"Studies\" \"Vénus\" \"unresolved\"\r\n"
        "# Preserve custom metadata and formatting\r\nnode\r\n{\r\n"
        "name = \"Vénus\"\r\ntype = \"vxFuture\"\r\n"
        "    path = \"a path = x.ply\"\r\n\tcustom = +1.0000000000000002  \r\n"
        "    pair = -0\t3.75e-5\r\n    color = 15.25 12 6\r\n"
        "    transform = [1 0 0 0 0 1 0 0 0 0 1 0 0 .4 0 1]\r\n}"
        "\nnode\n{\nname = \"B\"\ntype = \"vxInstance\"\nsource = \"Vénus\"\n}";
    const auto bytes=roundTrip(text);
    check(bytes.find(std::string("\1\1\0\0\0\0\0\xf0\x3f",9))!=std::string::npos,
          "Missing binary64 scalar one ULP above 1");
    check(bytes.find(std::string("\2\0\0\0\0\0\0\0\x80",9))!=std::string::npos,
          "Missing signed zero in binary64 pair");
    auto doc=decodeSceneFile("Court.vxb",bytes);
    check(doc.groups().size()==1 && doc.groups()[0].members.size()==2 &&
          doc.groupIndices(0)==std::vector<std::size_t>{0},"Lost saved group or unresolved member");
    check(doc.set(0,"custom","2.5"),"Edit did not apply");
    const auto edited=roundTrip(doc.serialize());
    check(doc.undo() && doc.serialize()==text,"Undo did not recover the original scene");
    check(edited!=bytes,"Edit did not reach binary storage");

    reject([&]{ encodeSceneFile("Court.vxb","invalid"); });
    reject([&]{ decodeSceneFile("Court.vx","invalid"); });
    reject([&]{ decodeSceneFile("Court.vxb",text); });
    reject([&]{ decodeSceneFile("Court.vx",bytes); });
    reject([&]{ decodeSceneFile("Court.vxb",bytes+"x"); });
    for (std::size_t i=0; i<bytes.size(); ++i) {
        reject([&]{ decodeSceneFile("Court.vxb",bytes.substr(0,i)); });
        auto corrupt=bytes;
        corrupt[i]^=1;
        reject([&]{ decodeSceneFile("Court.vxb",corrupt); });
    }
    auto corrupt=bytes;
    corrupt.replace(24,8,8,char(255));
    reject([&]{ decodeSceneFile("Court.vxb",corrupt); });
    // Individually valid chunks from different scenes of the same size.
    auto changed=text;
    changed[changed.find("1.0000")]='3';
    const auto split=32+text.size();
    auto mixed=roundTrip(changed).substr(0,split)+bytes.substr(split);
    reject([&]{ decodeSceneFile("Court.vxb",mixed); });

    for (int i=1; i<argc; ++i) {
        std::ifstream f(argv[i],std::ios::binary);
        check(bool(f),"Cannot open test scene");
        roundTrip({std::istreambuf_iterator<char>(f),{}});
    }
    std::cout<<"Studio binary scene round trips, precision, edits and corruption checks passed\n";
}
