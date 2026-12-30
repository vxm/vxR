#include "InstanceBake.h"

#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace studio;
namespace fs = std::filesystem;

namespace {
void check(bool ok, const char *why) { if (!ok) throw std::runtime_error(why); }

template<class F> void reject(Document &doc, F operation) {
    const auto scene = doc.serialize();
    const bool undo = doc.canUndo(), redo = doc.canRedo();
    try { operation(); }
    catch (const std::exception &) {
        check(scene == doc.serialize() && undo == doc.canUndo() && redo == doc.canRedo(),
              "Rejected bake changed the document or history");
        return;
    }
    throw std::runtime_error("Invalid bake accepted");
}

struct Fixture {
    fs::path dir = fs::temp_directory_path() /
        ("vxr-instance-bake-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Fixture() {
        check(fs::create_directory(dir), "Cannot create test directory");
        // Reordered properties, extra precision beyond float and an unused
        // vertex far outside the surface. The quad stands upright.
        std::ofstream(dir / "tile.ply")
            << "ply\nformat ascii 1.0\nelement vertex 5\nproperty double y\nproperty double z\n"
               "property double x\nelement face 1\nproperty list uchar int vertex_indices\nend_header\n"
               "-3.000000000003 7 4\n-3.000000000003 7 8\n-1 7 8\n-1 7 4\n"
               "-900 900 -900\n4 0 1 2 3\n";
        std::ofstream(dir / "bad.ply")
            << "ply\nformat ascii 1.0\nelement vertex 3\nproperty double x\nproperty double y\n"
               "property double z\nelement face 1\nproperty list uchar int vertex_indices\nend_header\n"
               "1 2 3\n1 2 3\n1 2 3\n3 0 1 2\n";
    }
    ~Fixture() {
        std::error_code ec;
        fs::remove(dir / "tile.ply", ec);
        fs::remove(dir / "bad.ply", ec);
        fs::remove(dir, ec);
    }
};

const std::string scene =
    "#vxR scene\n#format ascii 1.0\n"
    "node\n{\nname = \"copper\"\ntype = \"vxShader\"\nroughness = 0.4\n}\n"
    "node\n{\nname = \"tile\"\ntype = \"vxGeometry\"\nprototype = 1\nfilePath = \"../tile.ply\"\n"
    "shader = \"copper\"\ncolor = 255 200 100\n}\n"
    "node\n{\nname = \"tile_particle_1\"\ntype = \"vxCamera\"\n}";
const EvaluatedInstance settled{1, {1, .25, -2}, {1, 0, 0}, true};
const InstanceSnapshot snapshot{720, "tile", {settled, {2, {5, 2.25, 3}, {0, -1, 0}, false}}};

void bake(const fs::path &dir) {
    const auto bounds = loadPLYBounds(dir / "tile.ply");
    check(bounds.minimum == std::array<double, 3>{4, -3.000000000003, 7} &&
          bounds.maximum == std::array<double, 3>{8, -1, 7} && !bounds.hasUV &&
          std::abs(bounds.radius - std::hypot(2., 1.0000000000015)) < 1e-15,
          "Lost double precision, property order or face-only bounds");

    auto doc = Document::parse(scene);
    const auto first = bakeInstances(doc, snapshot, .25, dir / "scenes");
    const auto baked = doc.serialize();
    const auto reopened = Document::parse(baked);
    check(first == 3 && reopened.nodes().size() == 5 && reopened.nodes()[3].name != "tile_particle_1",
          "Wrong first placement index, count or name collision");
    const auto meshes = items(reopened, dir / "scenes");
    check(meshes.size() == 2 && meshes.front().path == dir / "tile.ply" && meshes.front().roughness == .4,
          "Prototype path or material changed");
    const Vec center{6, bounds.center[1], 7}, foot{4, bounds.minimum[1], 7};
    for (std::size_t i = 0; i < meshes.size(); ++i) {
        const auto &n = reopened.nodes()[first+i];
        const auto &m = meshes[i].model;
        const auto expected = snapshot.instances[i].position;
        const auto c = m.point(center), low = m.point(foot);
        check(n.type == "vxInstance" && n.active() && n.get("source") == "\"tile\"" && n.get("shader").empty(),
              "Baking should preserve prototype material inheritance");
        check(m.m[0] == m.m[5] && m.m[0] == m.m[10] && std::abs((low-c).length()-.25) < 1e-14,
              "Shape was distorted or did not fit the radius");
        check(c.x == expected.x && c.z == expected.z && std::abs(low.y-(expected.y-.25)) < 1e-14 &&
              low.y >= 0 && (i || low.y == 0), "Incorrect mesh centering, contact or clearance");
    }
    check(bakeInstances(doc, snapshot, .25, dir / "scenes") == 5 && doc.nodes().size() == 7 &&
          doc.undo() && doc.serialize() == baked, "Repeated bake collided or could not be undone");
    check(doc.undo() && doc.serialize() == scene && !doc.canUndo() && doc.redo() && doc.serialize() == baked,
          "Bake was not one reversible operation");
    check(doc.set(first, "shader", "\"copper\"") && doc.undo() && doc.serialize() == baked,
          "Placements must remain editable");

    auto burst = Document::parse(scene);
    ParticleEmitter e;
    e.count = maxBakeCount;
    e.prototype = "tile";
    e.intervalTicks = 0;
    check(bakeInstances(burst, evaluateParticles(e, 600), e.radius, dir / "scenes") == 3 &&
          burst.nodes().size() == maxBakeCount + 3 && burst.undo() && !burst.canUndo() &&
          burst.serialize() == scene, "Batch limit or rollback failed");
}

void invalid(const fs::path &dir) {
    auto doc = Document::parse(scene);
    const auto path = dir / "scenes";
    auto attempt = [&] { bakeInstances(doc, snapshot, .25, path); };
    for (double r : {0., -.1, .26, std::numeric_limits<double>::infinity()})
        reject(doc, [&] { bakeInstances(doc, snapshot, r, path); });
    for (const auto &s : std::vector<InstanceSnapshot>{
            {-1, "tile", {settled}}, {0, "missing", {settled}}, {0, "copper", {settled}},
            {0, "tile", {}}, {0, "tile", {settled, settled}},
            {0, "tile", {{1, {NAN, .5, 1}, {}, false}}},
            {0, "tile", {{1, {0, .5, 1}, {}, true}}},
            {0, "tile", std::vector<EvaluatedInstance>(maxBakeCount+1, settled)}})
        reject(doc, [&] { bakeInstances(doc, s, .25, path); });
    for (const auto &[key, raw] : std::vector<std::pair<std::string, std::string>>{
            {"prototype", "0"}, {"active", "\"false\""}, {"shader", "\"unknown\""}, {"emission", "1 1 1"},
            {"transform", "[1 0 0 0 0 1 0 0 0 0 1 0 1 0 0 1]"}, {"filePath", "\"../bad.ply\""},
            {"filePath", "\"../missing.ply\""}, {"glassAbsorption", "0 0 0"}}) {
        doc.set(1, key, raw);
        reject(doc, attempt);
        check(doc.undo(), "Failure removed preceding history");
    }
    doc.set(0, "albedoMap", "\"map.png\"");
    reject(doc, attempt);
    auto duplicate = Document::parse(scene + "\nnode\n{\nname = \"tile\"\ntype = \"vxShader\"\n}\n");
    reject(duplicate, [&] { bakeInstances(duplicate, snapshot, .25, path); });
}
} // namespace

int main() {
    try {
        Fixture fixture;
        bake(fixture.dir);
        invalid(fixture.dir);
        std::cout << "Particle bake checks passed\n";
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
