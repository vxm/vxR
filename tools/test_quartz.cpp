// Non-image tests for millimetre-scale crystals. No camera or light sampling.
#include "MeshInstance.h"
#include "Scene.h"
#include "Subsurface.h"

#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace vxCore;

namespace
{
void check(bool ok, const char *message)
{
    if (!ok) throw std::runtime_error(message);
}

auto tetrahedron()
{
    auto mesh = std::make_shared<TriangleMesh>();
    mesh->open();
    for (auto p : {v3s::zero, v3s::constX, v3s::constY, v3s::constZ})
        mesh->addVertexTransformed(p);
    mesh->addTriangle(0, 2, 1).computeArea();
    mesh->addTriangle(0, 1, 3).computeArea();
    mesh->addTriangle(0, 3, 2).computeArea();
    mesh->addTriangle(1, 2, 3).computeArea();
    mesh->close();
    mesh->updateBoundingBox();
    return mesh;
}

Matrix44 placement(scalar size)
{
    return Matrix44{size,0,0,0, 0,size,0,0, 0,0,size,0, -3.45,.56,1.26,1};
}

void flightTest(scalar size)
{
    // Chord length = size/2. Black albedo kills the first real collision.
    // Conditioning on the entry variate also catches reused random draws.
    const auto pose = placement(size);
    MeshInstance chip(tetrahedron(), pose);
    const auto start = pose.transformPoint({.25, .25, 0});
    GgxMaterial medium;
    medium.subsurfaceMeanFreePath = .001 / std::log(2.);
    const scalar expected = std::exp(-.5 * size / medium.subsurfaceMeanFreePath);
    std::array<int, 2> total{}, exits{};
    for (unsigned i = 0; i < 60000; ++i)
    {
        PathRng::beginSample(271828, 83, i);
        PathRng::Scope branch(PathRng::kWalk);
        const unsigned group = MU::getRand() >= .5;
        ++total[group];
        Color weight(1);
        Subsurface::transport(chip, start, v3s::constZ, medium, Color(0), weight,
            [&](const Collision &hit, const v3s &, v3s &, Color &) {
                check(std::abs(start.distance(hit.position()) - size*.5) < 1e-12, "wrong chord");
                ++exits[group];
                return false;
            });
        PathRng::endSample();
    }
    std::cout << "Chord " << size*500 << " mm, expected " << expected << ", observed "
              << double(exits[0])/total[0] << " and " << double(exits[1])/total[1] << '\n';
    for (int group : {0, 1})
        check(total[group] > 0 && std::abs(double(exits[group])/total[group]-expected) < .012,
              "free flights must be independent of the entry facet and measured in world space");
}

void bedTest(MeshBackend mode)
{
    GeoGrid::setBackend(mode);
    MeshInstance chip(tetrahedron(), placement(.002));
    const v3s p(.25, .25, .25);
    check(chip.subsurfaceExposed(p), "unsupported instances must remain exposed");
    chip.addSubsurfaceBed(tetrahedron());
    check(!chip.subsurfaceExposed(p), "exit inside the support sees air");
    check(chip.subsurfaceExposed({.25, .500001, .25}), "exit above the support was masked");
    check(chip.subsurfaceExposed({.75, .01, .75}), "outside support footprint");
    check(!chip.subsurfaceExposed({.25, -.01, .25}), "below support AABB sees air");
}

void bedSyntaxTest()
{
    SceneParser parser("");
    bool rejected = false;
    try
    {
        parser.parseAttribute("subsurfaceBed = sand drifts");
    }
    catch (const std::invalid_argument &)
    {
        rejected = true;
    }
    check(rejected, "unquoted bed names silently dropped");
}

// Bind the actual materials and meshes, without building a camera, loading
// the HDRI, tracing a frame or invoking the application's test runner.
class MaterialScene : public Scene
{
public:
    MaterialScene() : Scene(nullptr, "bvh")
    {
        std::string path = std::string(VXR_SOURCE_DIR) + "/scenes/brutalist/fallen-quartz.vx";
        FileUtils::path = FileUtils::removeLastFileOnRoute(path);
        m_nodeDB = std::make_shared<SceneParser>(path);
        check(m_nodeDB->procesScene() == VS::kSuccess, "quartz scene parse failed");
        buildDefaultShader();
        buildShaders();
        buildGeometries(1);
    }

    GgxMaterial checkChips()
    {
        unsigned floor = 0, rim = 0;
        for (const auto &node : m_nodeDB->getNodesByType("vxInstance"))
        {
            auto chip = std::static_pointer_cast<MeshInstance>(node->node());
            const auto &medium = chip->shader()->ggx();
            check(bool(medium), "missing GGX");
            if (!node->attribute("subsurfaceBed"))
            {
                check(medium->subsurfaceMeanFreePath == 0, "unseated SSS");
                continue;
            }
            check(medium->roughBoundary && medium->subsurfaceGuides &&
                  medium->subsurfaceMeanFreePath == .0024, "unexpected quartz material");
            bool buried = false, exposed = false;
            for (auto p : chip->source().vertices())
            {
                if (chip->subsurfaceExposed(chip->transform().transformPoint(p))) exposed = true;
                else buried = true;
            }
            if (node->name().find("stone") == 0)
            {
                check(buried && exposed, "floor chip has no support or no exposed facet");
                ++floor;
            }
            else
            {
                check(buried, "rim chip is floating");
                ++rim;
            }
        }
        std::cout << "Checked " << floor << " floor chips and " << rim << " rim chips\n";
        check(floor == 321 && rim == 1493, "missing quartz instances");
        return *std::static_pointer_cast<Shader>(m_nodeDB->getNodeByName("milkyQuartz")->node())->ggx();
    }
};

void boundaryTest(const GgxMaterial &medium)
{
    const auto pose = placement(.006);
    MeshInstance chip(tetrahedron(), pose);
    const auto p = pose.transformPoint({.25, .25, 0});
    const auto n = v3s::constMinusZ;
    const Color tint(.984, .977, .96, 1);
    chip.setColor(tint);
    const GgxBrdf entry(medium, tint, n, n, p, &chip, 0, &n);
    unsigned transmitted = 0, reflected = 0, scattered = 0;
    for (unsigned i = 0; i < 8000; ++i)
    {
        PathRng::beginSample(271828, 719, i);
        PathRng::Scope branch(PathRng::kWalk);
        const auto event = entry.enter();
        Color weight(event.weight);
        if (event.weight > 0)
            Subsurface::transport(chip, Subsurface::inside(p, n), event.direction, medium, tint, weight,
                [&](const Collision &hit, const v3s &outward, v3s &dir, Color &throughput) {
                    check(std::isfinite(throughput.r()) && throughput.r() >= 0, "bad throughput");
                    if (throughput.r() > throughput.b()) ++scattered;
                    GgxBrdf exit(medium, hit.color(), hit.normal(), dir, hit.position(), &chip, 0, &outward);
                    if (!exit.valid()) return false;
                    exit.setExit();
                    const auto sample = exit.sampleExit();
                    if (!(sample.weight > 0)) return false;
                    if (sample.reflected)
                    {
                        check(sample.direction.dot(outward) < 0, "internal reflection escaped");
                        dir = sample.direction;
                        throughput *= sample.weight;
                        ++reflected;
                        return true;
                    }
                    const auto e = exit.evaluate(sample.direction);
                    check(sample.direction.dot(outward) > 0 && e.pdf > 0 &&
                          std::abs(e.projected.r()/e.pdf - sample.weight) < 1e-8, "inconsistent exit PDF");
                    ++transmitted;
                    return false;
                });
        PathRng::endSample();
    }
    check(transmitted && reflected && scattered, "missing transport events");
}
}

int main()
{
    try
    {
        GeoGrid::setBackend(MeshBackend::kBvh);
        PathRng::setEnabled(true);
        flightTest(.002);
        flightTest(.004);
        bedSyntaxTest();
        for (auto mode : {MeshBackend::kRef, MeshBackend::kCsr, MeshBackend::kBvh})
            bedTest(mode);
        MaterialScene scene;
        boundaryTest(scene.checkChips());
        std::cout << "Quartz transport checks passed\n";
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
