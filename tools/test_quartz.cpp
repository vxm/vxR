// Non-image tests for millimetre-scale crystals. No camera or light sampling.
#include "MeshInstance.h"
#include "CompensatedSum.h"
#include "Scene.h"
#include "Subsurface.h"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace vxCore;

namespace
{
void check(bool ok, const char *message)
{
    if (!ok) throw std::runtime_error(message);
}

auto tetrahedron(scalar height = 1)
{
    auto mesh = std::make_shared<TriangleMesh>();
    mesh->open();
    for (auto p : {v3s::zero, v3s::constX, v3s::constY * height, v3s::constZ})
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

auto sandBed(scalar height, const Color &color)
{
    auto mesh = tetrahedron(height);
    auto shader = std::make_shared<Lambert>();
    // An index-matched, flat sand layer has a purely Lambertian response.
    GgxMaterial sand{.4, 0, 1};
    sand.sandGrainSize = .0015;
    sand.sandRelief = 0;
    sand.sandQuartzFraction = 0;
    shader->setGgx(sand);
    mesh->setShader(shader);
    mesh->setColor(color);
    return mesh;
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

    const auto lower = sandBed(1, Color(.4)), upper = sandBed(2, Color(.6));
    const auto solid = tetrahedron(.6);
    for (bool reverse : {false, true})
    {
        MeshInstance layered(tetrahedron(), placement(.002));
        if (reverse) layered.addSubsurfaceBed(solid);
        layered.addSubsurfaceBed(reverse ? lower : upper);
        layered.addSubsurfaceBed(reverse ? upper : lower);
        if (!reverse) layered.addSubsurfaceBed(solid);
        SandContact sand;
        check(!layered.subsurfaceExposed({.25, .75, .25}, &sand) && sand.bed == upper.get(),
              "missed upper sand layer");
        check(!layered.subsurfaceExposed({.25, .4, .25}, &sand) && sand.bed == lower.get() &&
              sand.projection.color().r() == .4, "wrong sand layer or pigment");
        check(!layered.subsurfaceExposed(p, &sand) && !sand.bed, "sand leaked through solid");
        check(layered.subsurfaceExposed({.25, 1.01, .25}, &sand) && !sand.bed, "masked air");
    }
}

void bedSyntaxTest()
{
    SceneParser parser("");
    for (const char *text : {"subsurfaceBed = sand drifts", "subsurfaceSandReturn = true"})
    {
        bool rejected = false;
        try { parser.parseAttribute(text); }
        catch (const std::invalid_argument &) { rejected = true; }
        check(rejected, "malformed bed setting silently dropped");
    }
}

void returnTest()
{
    const v3s p(.25, .25, .25);
    const auto n = v3s(2, -3, 1).unit(); // deliberately different from the vertical probe
    const auto bed = sandBed(1, Color(.85, .6, .27, 1));
    MeshInstance chip(tetrahedron(), Matrix44::identity44);
    chip.addSubsurfaceBed(bed);
    SandContact sand;
    check(!chip.subsurfaceExposed(p, &sand) && sand.bed == bed.get(), "missing sand contact");
    const Collision hit(p, n, Color(1));
    const auto across = (n + n.cross(v3s::constZ)).unit();
    const GgxBrdf::BoundarySample exit{across, .72, false};
    GgxMaterial crystal{0, 0, 1};
    crystal.subsurfaceMeanFreePath = .0024;
    crystal.roughBoundary = true;
    const Subsurface::RoughInterface face{chip, crystal, hit, n, 0};
    v3s dir;
    Color weight(1);
    check(!face.scatterFromSand(sand, exit, dir, weight), "opted-out bed scattered light");
    crystal.subsurfaceSandReturn = true;
    check(!face.scatterFromSand({}, exit, dir, weight), "opaque support scattered light");
    check(!face.scatterFromSand(sand, {across, 1, true}, dir, weight), "reflected exit reached bed");
    check(!face.scatterFromSand(sand, {across, 0, false}, dir, weight), "masked exit reached bed");
    const auto pigment = GgxBrdf(*bed->shader()->ggx(), bed->color(), n, n, p, bed.get()).albedo();
    // Conditional on one exit, a matched return retains exactly rho per
    // visit. Its direction has cosine density about the crystal's inward axis.
    constexpr unsigned count = 100000;
    scalar cosine = 0;
    for (unsigned i = 0; i < count; ++i)
    {
        PathRng::beginSample(133, 17, i);
        weight = Color(.8);
        check(face.scatterFromSand(sand, exit, dir, weight), "matched return was lost");
        check(dir.dot(n) < 0 && std::abs(dir.length()-1) < 1e-12, "invalid return direction");
        cosine -= dir.dot(n);
        const auto expected = pigment * (.8 * exit.weight);
        check(std::abs(weight.r()-expected.r()) < 1e-12 && std::abs(weight.g()-expected.g()) < 1e-12 &&
              std::abs(weight.b()-expected.b()) < 1e-12, "wrong Lambertian return weight");
        PathRng::endSample();
    }
    std::cout << "Matched contact mean cosine " << cosine/count << " (expected 2/3)\n";
    check(std::abs(cosine/count - 2./3) < .004, "wrong contact hemisphere");

    // For a smooth air-quartz interface, integrate exterior Fresnel over
    // the cosine distribution, then sum the geometric series of returns.
    crystal.ior = 1.54;
    scalar fresnel = 0;
    for (unsigned i = 0; i < 4096; ++i)
    {
        scalar ct;
        const scalar mu = (i+.5)/4096;
        fresnel += 2*mu*GgxBrdf::dielectricFresnel(mu, 1/crystal.ior, ct)/4096;
    }
    RadianceSum sum;
    for (unsigned i = 0; i < count; ++i)
    {
        PathRng::beginSample(237, 23, i);
        weight = Color(1);
        if (face.scatterFromSand(sand, exit, dir, weight))
        {
            check(dir.dot(n) < 0, "quartz re-entry was on the wrong side");
            sum.add(weight);
        }
        PathRng::endSample();
    }
    auto compare = [&](scalar rho, scalar total) {
        const scalar expected = rho*(1-fresnel)/(1-rho*fresnel);
        const scalar measured = total/(exit.weight*count);
        std::cout << "Smooth pore return " << measured << " (expected " << expected << ")\n";
        // GGX floors alpha at 0.001, so the smooth limit is approximate.
        check(std::abs(measured-expected) < .003, "repeated Fresnel return is biased");
    };
    compare(pigment.r(), sum.value().r());
    compare(pigment.g(), sum.value().g());
    compare(pigment.b(), sum.value().b());
    sand.projection.setColor(Color(0));
    weight = Color(1);
    check(!face.scatterFromSand(sand, exit, dir, weight), "black matched backing returned energy");
}

// Follow a unit-weight probe from an exposed facet until absorption or
// escape. The same boundary code drives the integrator, without lighting.
Color escapedWeight(const MeshInstance &chip, const v3s &p, const v3s &n,
                    unsigned sample, bool allowReturn)
{
    PathRng::beginSample(128, 43, sample);
    PathRng::Scope branch(PathRng::kWalk);
    auto medium = *chip.shader()->ggx();
    medium.subsurfaceSandReturn = allowReturn;
    const GgxBrdf entry(medium, chip.color(), n, n, p, &chip, 0, &n);
    const auto initial = entry.enter();
    Color result(0), weight(initial.weight);
    if (initial.weight > 0)
        Subsurface::transport(chip, Subsurface::inside(p, n), initial.direction, medium, entry.albedo(), weight,
            [&](const Collision &hit, const v3s &outward, v3s &dir, Color &throughput) {
                const Subsurface::RoughInterface face{chip, medium, hit, outward, 0};
                const bool continuing = face.interact(&chip, dir, throughput, [&](const auto &, const auto &event) {
                    check(chip.subsurfaceExposed(hit.position()), "buried exit sampled the exterior");
                    if (!event.reflected && event.weight > 0) result = throughput * event.weight;
                });
                if (continuing)
                {
                    check(dir.dot(outward) < 0, "continuation escaped");
                    for (const auto c : {throughput.r(), throughput.g(), throughput.b()})
                        check(c >= 0 && std::isfinite(c), "invalid interior throughput");
                }
                return continuing;
            });
    PathRng::endSample();
    return result;
}

struct ProbeCounts
{
    unsigned pairs = 0, recovered = 0;
    Color returned{0};

    void probe(const MeshInstance &chip)
    {
        const auto pose = chip.transform();
        v3s top, n;
        // On the most buried chips even the highest face centre can be
        // covered. Move towards an exposed vertex but stay off the edge.
        bool found = false;
        for (scalar fraction : {1., .25, .0625})
        {
            scalar height = -std::numeric_limits<scalar>::infinity();
            for (const auto &tri : chip.source().triangles())
            {
                const auto centre = pose.transformPoint((tri.p1 + tri.p2 + tri.p3) / 3.);
                for (auto vertex : {tri.p1, tri.p2, tri.p3})
                {
                    const auto p = centre*fraction + pose.transformPoint(vertex)*(1-fraction);
                    if (p.y() <= height || !chip.subsurfaceExposed(p)) continue;
                    height = p.y();
                    top = p;
                    n = chip.worldNormal(tri.normal()).unit();
                    found = true;
                }
            }
            if (found) break;
        }
        check(found, "no exposed facet for floor probe");
        for (unsigned i = 0; i < 16; ++i, ++pairs)
        {
            const auto a = escapedWeight(chip, top, n, pairs, false);
            const auto b = escapedWeight(chip, top, n, pairs, true);
            if (a.r() + a.g() + a.b() > 0)
                check(a.r() == b.r() && a.g() == b.g() && a.b() == b.b(), "unrelated path changed");
            else if (b.r() + b.g() + b.b() > 0)
            {
                returned += b;
                ++recovered;
            }
        }
    }
};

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
        unsigned floor = 0, rim = 0, sandRim = 0, solidRim = 0;
        ProbeCounts probes;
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
            check(medium->roughBoundary && medium->subsurfaceGuides && medium->subsurfaceSandReturn &&
                  medium->subsurfaceMeanFreePath == .0024, "unexpected quartz material");
            bool sandy = false, blocked = false, exposed = false;
            for (auto p : chip->source().vertices())
            {
                SandContact contact;
                if (chip->subsurfaceExposed(chip->transform().transformPoint(p), &contact)) exposed = true;
                else if (contact.bed) sandy = true;
                else blocked = true;
            }
            if (node->name().find("stone") == 0)
            {
                check(sandy && !blocked && exposed, "floor chip needs exposed and sand-covered vertices");
                probes.probe(*chip);
                ++floor;
            }
            else
            {
                check(sandy || blocked, "rim chip is floating");
                if (sandy) ++sandRim;
                if (blocked) ++solidRim;
                ++rim;
            }
        }
        std::cout << "Checked " << floor << " floor chips and " << rim << " rim chips\n";
        check(floor == 321 && rim == 1493, "missing quartz instances");
        std::cout << "Bed contacts on Venus (vertices): " << sandRim << " chips touch sand, "
                  << solidRim << " touch copper\n";
        check(solidRim && sandRim, "lost copper or deposit contacts");
        std::cout << "Returned " << probes.recovered << " additional paths in " << probes.pairs
                  << " paired floor probes\n";
        check(probes.pairs == 16*floor && probes.recovered && probes.returned.r() > probes.returned.b() &&
              probes.returned.b() > 0, "no warm through-crystal return");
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
        returnTest();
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
