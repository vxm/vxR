#include "Mesh.h"

#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;
using namespace studio;

static void check(bool ok, const char *why) {
    if (!ok) throw std::runtime_error(why);
}

static void validate(const Mesh &mesh, bool checkWinding = true) {
    check(!mesh.vertices.empty() && !mesh.indices.empty() && mesh.indices.size()%3 == 0, "Empty mesh");
    for (const auto &v : mesh.vertices) {
        check(std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z), "Bad position");
        check(std::abs(v.nx*v.nx+v.ny*v.ny+v.nz*v.nz-1) < 1.e-5, "Bad unit normal");
    }
    for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
        auto a = mesh.vertices.at(mesh.indices[i]);
        auto b = mesh.vertices.at(mesh.indices[i+1]);
        auto c = mesh.vertices.at(mesh.indices[i+2]);
        const auto x = (b.y-a.y)*(c.z-a.z)-(b.z-a.z)*(c.y-a.y);
        const auto y = (b.z-a.z)*(c.x-a.x)-(b.x-a.x)*(c.z-a.z);
        const auto z = (b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
        if (checkWinding) check(x*a.nx+y*a.ny+z*a.nz > 0, "Winding disagrees with shading");
    }
}

template<class F> static void rejects(F fn) {
    try { fn(); }
    catch (const std::runtime_error &) { return; }
    throw std::runtime_error("Malformed asset accepted");
}

static void fixtures() {
    const fs::path dir = fs::temp_directory_path() /
        ("vxr-mesh-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    check(fs::create_directory(dir), "Cannot create test directory");
    const auto path = dir / "fixture";
    const std::string header = "ply\nformat ascii 1.0\nelement vertex 4\nproperty float y\n"
        "property float z\nproperty float x\nproperty float nx\nproperty float ny\nproperty float nz\n"
        "element face 1\nproperty list uchar int vertex_indices\nend_header\n";
    const std::string points = "0 0 0 0 1 1\n0 1 0 0 1 1\n0 1 1 0 1 1\n0 0 1 0 1 1\n";
    std::ofstream(path) << header << points << "4 0 1 2 3\n";
    const auto quad = loadPLY(path, false);
    validate(quad);
    check(quad.indices.size() == 6 && quad.vertices.size() == 4 && quad.vertices[0].nz > .7,
          "Authored normals or quad lost");
    for (const char *face : {"", "3 0 1 4", "3 0 1 -2", "4 1 2 3", "4 1 2 3 0 4"}) {
        std::ofstream(path) << header << points << face;
        rejects([&] { loadPLY(path, false); });
    }
    std::ofstream(path) << "ply\nformat ascii 1.0\nelement vertex 4294967295\n";
    rejects([&] { loadPLY(path, true); });
    std::ofstream(path) << "VXH1 2 2\n";
    rejects([&] { loadHeight(path, 1, 1, 1); });
    std::ofstream(path) << "VXH1 4294967295 4294967295\n";
    rejects([&] { loadHeight(path, 1, 1, 1); });
    std::ofstream(path, std::ios::binary) << "VXH1 2 2\n" << std::string(32, char(255));
    rejects([&] { loadHeight(path, 1, 1, 1); });
    // Four samples [0,1,1,2] at scale 2 form an exact plane with a
    // shorter diagonal joining the samples at height 2.
    std::ofstream(path, std::ios::binary) << "VXH1 2 2\n" << std::string(8, 0)
        << std::string(6, 0) << "\xf0\x3f" << std::string(6, 0) << "\xf0\x3f"
        << std::string(7, 0) << '\x40';
    const auto ramp = loadHeight(path, 2, 4, 2);
    validate(ramp);
    const auto &v = ramp.vertices.front();
    check(std::abs(v.nx+2./3) < 1.e-6 && std::abs(v.nz+1./3) < 1.e-6 &&
          ramp.vertices.back().y == 4, "Height scale or boundary normal");
    for (std::size_t i = 0; i < 6; i += 3) {
        int shared = 0;
        for (std::size_t j = i; j < i+3; ++j)
            shared += ramp.indices[j] == 1 || ramp.indices[j] == 2;
        check(shared == 2, "VXH1 shorter diagonal");
    }
    fs::remove(path);
    fs::remove(dir);
}

int main(int argc, char **argv) {
    const auto root = argc > 1 ? fs::path(argv[1]) : fs::absolute(__FILE__).parent_path().parent_path();
    const auto scene = root / "scenes/brutalist";
    validate(sphereMesh());
    validate(cylinderMesh());
    validate(boxMesh());
    validate(planeMesh());
    validate(loadPLY(scene / "stair.ply", false));
    validate(loadPLY(scene / "piers.ply", false));
    validate(loadPLY(scene / "gallery.ply", false));
    const auto sand = loadHeight(scene / "drifts.vxh", 30, 50, 1);
    validate(sand);
    check(sand.vertices.front().x == -15 && sand.vertices.back().z == 25, "VXH1 extent");
    const auto venus = loadPLY(root / "scenes/garden/venus.ply", true);
    validate(venus, false);
    check(venus.vertices.size() == 303512 && venus.indices.size() == 3*607274, "Venus topology");
    fixtures();
    std::cout << "Preview geometry passed\n";
}
