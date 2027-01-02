// Non-image tests for millimetre-scale crystals. No scene lighting.
#include "LightPaths.h"
#include "MeshInstance.h"
#include "CompensatedSum.h"
#include "Scene.h"
#include "Subsurface.h"
#include "SandPacking.h"
#include "SandSampling.h"
#include "Bvh.h"
#include "QuartzPhase.h"
#include "quartz_sand_fit.h"

#include <array>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <cmath>
#include <iostream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>

using namespace vxCore;

namespace
{
void check(bool ok, const char *message)
{
    if (!ok) throw std::runtime_error(message);
}

#include "quartz_optics_test.h"
#include "quartz_spectral_test.h"
#include "spectral_path_test.h"
#include "sand_stain_fit.h"
#include "sand_sampling_test.h"

void sandFitTest()
{
    const auto &sand = MineralOptics::quartzQS550();
    const auto w = QuartzSandFit::check(sand.absorption[0], sand.scattering[0]);
    check(std::abs(w.albedo - QuartzSandFit::target.albedo) < .003 &&
          std::abs(w.cosine - QuartzSandFit::target.cosine) < .008, "QS550 whole-grain response changed");
    check(std::abs(QuartzSandFit::check(0, sand.scattering[0]).albedo-1) < 1e-12,
          "lossless sphere lost energy");
    std::cout << "QS550 single grain: albedo " << w.albedo << ", forward cosine " << w.cosine << '\n';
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
            [&](const Collision &hit, const v3s &, v3s &, Color &, v3s &) {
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

void sandSegmentTest()
{
    // Two open, gently sloped patches. A horizontal flight through the
    // gap crosses no triangles, so testing surface hits alone misses it.
    auto bed = std::make_shared<TriangleMesh>();
    bed->open();
    for (scalar x : {0., 1.})
        for (scalar u : {x, x + .8})
            for (scalar z : {0., 1.})
                bed->addVertexTransformed({u, .8 + .1*z, z});
    for (unsigned i : {0u, 4u})
    {
        bed->addTriangle(i, i+1, i+2).computeArea();
        bed->addTriangle(i+2, i+1, i+3).computeArea();
    }
    bed->close();
    bed->updateBoundingBox();
    bed->setShader(sandBed(1, Color(.5))->shader());
    MeshInstance chip(tetrahedron(), placement(.002));
    chip.addSubsurfaceBed(bed);
    const v3s a(.1, .3, .2), b(.75, .3, .2), c(1.62, .3, .2);
    SandContact origin, end;
    check(!chip.subsurfaceExposed(a, &origin) && origin.bed == bed.get(), "missing segment origin");
    check(chip.sandSegment(origin, a, b), "shared triangle edge interrupted sand");
    check(!chip.subsurfaceExposed(c, &end) && end.bed == bed.get() &&
          !chip.sandSegment(origin, a, c), "flight crossed an open sand gap");

    Collision surface;
    v3s outward;
    const v3s top(.1, .82, .2);
    for (const auto &target : {top, top + v3s::constY})
    {
        check(chip.traceSandSegment(origin, a, target, surface, outward) == SandEnd::Surface &&
              surface.isValid() && surface.position().distance(top) < 1e-12,
              "missed the first sand-air boundary or its endpoint");
        check(outward.distance(v3s(0, 1, -.1).unit()) < 1e-12 && outward.dot(target-a) > 0,
              "wrong geometric normal at sloped sand exit");
        const auto reflected = v3s::constY - outward*(2*outward.y());
        const auto start = surface.position();
        check(chip.traceSandSegment(origin, start, start + reflected*.2, surface, outward) == SandEnd::Inside &&
              !surface.isValid(), "reflection immediately hit the launch facet");
    }
    check(chip.traceSandSegment(origin, a, {1.62, .9, .2}, surface, outward) == SandEnd::Blocked &&
          !surface.isValid(), "reported a sand exit beyond an open hole");

    auto copper = tetrahedron(.6);
    copper->translate({.4, 0, 0});
    chip.addSubsurfaceBed(copper);
    check(chip.sandSegment(origin, a, {.31, .3, .2}), "copper blocked a shorter flight");
    check(!chip.subsurfaceExposed(b, &end) && end.bed == bed.get() &&
          !chip.sandSegment(origin, a, b), "flight crossed copper between buried endpoints");
}

void sandEnvelopeTest()
{
    // Two translated height fields overlap with h = max(-x, x). A path
    // beneath the valley crosses both buried faces without leaving sand.
    auto shader = sandBed(1, Color(.5))->shader();
    auto sand = *shader->ggx();
    sand.sandGrainRadius = .0005;
    sand.sandSurfaceTransport = true;
    shader->setGgx(sand);
    auto field = [&](int slope, bool marked = true) {
        const unsigned nx = slope < 0 ? 4 : 6, nz = 4;
        const scalar offset = slope < 0 ? 0 : 1;
        auto mesh = std::make_shared<TriangleMesh>();
        mesh->setTransform(Matrix44{1,0,0,0, 0,1,0,0, 0,0,1,0, offset,0,0,1});
        mesh->setWindingVisibility();
        mesh->open();
        for (unsigned j = 0; j < nz; ++j)
            for (unsigned i = 0; i < nx; ++i)
                mesh->addVertexTransformed({i-1.5-offset, slope*(i-1.5), j-1.5});
        for (unsigned j = 0; j+1 < nz; ++j)
            for (unsigned i = 0; i+1 < nx; ++i)
            {
                const auto a = j*nx+i;
                mesh->addTriangle(a, a+nx, a+nx+1).computeArea();
                mesh->addTriangle(a, a+nx+1, a+1).computeArea();
            }
        mesh->close();
        if (marked) mesh->setHeightLayout(nx, nz);
        mesh->updateBoundingBox();
        mesh->setShader(shader);
        mesh->setColor(Color(.5));
        return mesh;
    };
    const auto left = field(-1), right = field(1);
    const v3s a(-.375,-.125,.1875), b(.375,-.125,.1875);
    const auto source = tetrahedron();
    const TriangleMesh *lattice = nullptr;
    for (bool reverse : {false, true})
    {
        MeshInstance chip(source, placement(.002));
        chip.addSubsurfaceBed(reverse ? right : left);
        chip.addSubsurfaceBed(reverse ? left : right);
        if (!lattice) lattice = &chip.sandLattice(*left);
        check(&chip.sandLattice(*left) == lattice && &chip.sandLattice(*right) == lattice,
              "connected sand packing depends on entry or attachment order");
        SandContact origin;
        check(!chip.subsurfaceExposed(a, &origin) && origin.bed == left.get(),
              "missing exposed slope at the start of a sand flight");
        Collision hit;
        v3s n;
        const TriangleMesh *exit = nullptr;
        check(chip.traceSandSegment(origin, a, b, hit, n) == SandEnd::Inside && !hit.isValid(),
              "a buried height field terminated the flight");
        // Continue the original walk and emerge on the opposite side.
        check(chip.traceSandSegment(origin, b, b+v3s::constY, hit, n, &exit) == SandEnd::Surface &&
              exit == right.get() && hit.position().distance({.375,.375,.1875}) < 1e-12 &&
              n.distance(v3s(-1,1,0).unit()) < 1e-12, "lost the actual exit field or its normal");
        const auto up = v3s::constY*.25;
        check(chip.traceSandSegment(origin, a+up, b+up, hit, n, &exit) == SandEnd::Surface &&
              exit == left.get() && hit.position().distance({-.125,.125,.1875}) < 1e-12 &&
              n.distance(v3s(1,1,0).unit()) < 1e-12, "buried endpoints hid a valley of air");
        const v3s seam(0,0,.1875);
        check(chip.traceSandSegment(origin, seam-up, seam, hit, n, &exit) == SandEnd::Surface &&
              hit.isValid() && hit.position().distance(seam) < 1e-12 &&
              (exit == left.get() || exit == right.get()), "tied endpoint lost its sand-air exit");

        // Air requires y-x > 0 AND y+x > 0. Intersect the two exact
        // half-lines to test crossings of cell edges and diagonals.
        for (unsigned sample=0; sample<1024; ++sample)
        {
            PathRng::beginSample(9821, 1648, sample);
            const auto x = PathRng::next(2.8)-1.4;
            const v3s from(x, std::abs(x)-.001-PathRng::next(1.4), PathRng::next(2.8)-1.4);
            const v3s to(PathRng::next(2.8)-1.4, PathRng::next(2.8)-.9, PathRng::next(2.8)-1.4);
            PathRng::endSample();
            scalar first=0, last=1;
            for (scalar sign : {-1.,1.})
            {
                const auto f = from.y()+sign*from.x(), g = to.y()+sign*to.x();
                if (f <= 0 && g <= 0) last = 0;
                else if (f < 0) first = std::max(first, f/(f-g));
                else if (g < 0) last = std::min(last, f/(f-g));
            }
            const auto end = chip.traceSandSegment(origin,from,to,hit,n,&exit);
            if (first < last)
            {
                const auto point = from + (to-from)*first;
                check(end == SandEnd::Surface && hit.position().distance(point) < 1e-11 &&
                      exit == (point.x() < 0 ? left.get() : right.get()), "wrong first envelope crossing");
            }
            else check(end == SandEnd::Inside && !hit.isValid() && !exit, "spurious air gap in continuous sand");
        }
        auto solid = tetrahedron();
        solid->translate({-.125,-.5,0});
        chip.addSubsurfaceBed(solid);
        check(chip.traceSandSegment(origin, a, b, hit, n) == SandEnd::Blocked && !hit.isValid(),
              "merging the height fields bypassed an opaque obstacle");
    }

    const auto distinct = field(1), tinted = field(1);
    auto other = std::make_shared<Lambert>();
    other->setGgx(sand);
    distinct->setShader(other);
    tinted->setColor(Color(.2));
    for (const auto &separate : {distinct, tinted, field(1, false)})
    {
        MeshInstance chip(source, placement(.002));
        chip.addSubsurfaceBed(left);
        chip.addSubsurfaceBed(separate);
        SandContact origin;
        Collision hit;
        v3s n;
        check(&chip.sandLattice(*left) != &chip.sandLattice(*separate) &&
              !chip.subsurfaceExposed(a, &origin) && origin.bed == left.get() &&
              chip.traceSandSegment(origin, a, b, hit, n) == SandEnd::Blocked && !hit.isValid(),
              "merged incompatible or unmarked sand surfaces");
    }
}

void bedTest(MeshBackend mode)
{
    GeoGrid::setBackend(mode);
    sandSegmentTest();
    sandEnvelopeTest();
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
        Collision surface;
        v3s outward;
        check(layered.traceSandSegment(sand, {.25, .4, .25}, {.25, .9, .25}, surface, outward) ==
              SandEnd::Blocked && !surface.isValid(), "hidden lower layer admitted sky light");
        check(!layered.subsurfaceExposed(p, &sand) && !sand.bed, "sand leaked through solid");
        check(layered.subsurfaceExposed({.25, 1.01, .25}, &sand) && !sand.bed, "masked air");
    }
}

void bedSyntaxTest()
{
    SceneParser parser("");
    Node pigment;
    pigment.addAttribute(parser.parseAttribute("color = 102 102 98"));
    const auto gallery = pigment.getColor("color");
    check(gallery.r() == .3984375 && gallery.g() == .3984375 && gallery.b() == .3828125,
          "scene colour scale changed");
    std::ostringstream tint;
    tint << "color = " << std::setprecision(std::numeric_limits<scalar>::max_digits10)
         << std::nextafter(102., 103.) << ' ' << std::nextafter(102., 101.) << " 9.8000000000000014e1";
    pigment.setAttributes({parser.parseAttribute(tint.str())});
    const auto precise = pigment.getColor("color");
    check(precise.r() == std::nextafter(gallery.r(), 1.) && precise.g() == std::nextafter(gallery.g(), 0.) &&
          precise.b() == std::nextafter(gallery.b(), 1.), "scene parser lost a binary64 colour step");
    for (const char *text : {"subsurfaceBed = sand drifts", "subsurfaceSandReturn = true", "sandSurfaceTransport = on",
                             "sandGrainRadius = inf", "sandScatterDistance = missing", "sandStain = limonite",
                             "sandStainMap = unquoted", "sandStainOrigin = bad", "sandStainSize = bad",
                             "spectralTransport = yes", "lensGhosts = yes", "splitPower = bad"})
    {
        bool rejected = false;
        try { parser.parseAttribute(text); }
        catch (const std::invalid_argument &) { rejected = true; }
        check(rejected, "malformed bed setting silently dropped");
    }
}

// Tiny VXH fixtures in a private directory. The renderer owns all the
// coefficients after loading, so the file can go away immediately.
std::shared_ptr<const SandStainMap> stainMap(std::array<double,4> samples, v2s extent = {4,6})
{
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / ("vxr-stain-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    check(fs::create_directory(root), "cannot create stain fixture directory");
    struct Fixture {
        fs::path path;
        ~Fixture() {
            std::error_code ec;
            fs::remove(path, ec);
            fs::remove(path.parent_path(), ec);
        }
    } fixture{root / "test.vxh"};
    std::ofstream file(fixture.path, std::ios::binary);
    file << "VXH1 2 2\n";
    const std::uint16_t one = 1;
    for (auto &x : samples)
    {
        auto p = reinterpret_cast<char *>(&x);
        if (!*reinterpret_cast<const unsigned char *>(&one)) std::reverse(p, p+sizeof(x));
        file.write(p, sizeof(x));
    }
    file.close();
    return std::make_shared<SandStainMap>(fixture.path.string(), v2s(-2,-3), extent);
}

void stainMapTest()
{
    const auto map = stainMap({0,.25,.75,1});
    check(map->fractionAt({-2, 9,-3}, .42) == 0 && map->fractionAt({2,-9,3}, .42) == 1 &&
          map->fractionAt({-1, 5,0}, .42) == .4375 && map->fractionAt({-1,-5,0}, .42) == .4375 &&
          map->fractionAt({2.01,0,0}, .42) == .42, "stain position, interpolation or boundary");
    for (double invalid : {-.01, 1.01, std::numeric_limits<double>::infinity()})
    {
        bool rejected = false;
        try { stainMap({0,invalid,.25,1}); } catch (const std::invalid_argument &) { rejected = true; }
        check(rejected, "invalid stain coverage");
    }
    bool rejected = false;
    try { stainMap({0,1,0,1}, {0,1}); } catch (const std::invalid_argument &) { rejected = true; }
    check(rejected, "zero stain map size");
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
    const Subsurface::RoughInterface face{chip, crystal, hit, n};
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

void packingTest()
{
    const SandPacking::Packing field{.56, 319};
    unsigned contacts = 0, caps = 0;
    PathRng::beginSample(123, 456, 789);
    for (int i = 0; i < 20000; ++i)
    {
        const v3s p(MU::getRand(80)-40, MU::getRand(80)-40, MU::getRand(80)-40);
        const auto d = Subsurface::scatter(v3s::constX, 0);
        const auto a = field.at(p);
        const auto step = field.next(p, d, a);
        check(step.distance > 0 && field.at(p + d*(step.distance*.5)) == a, "skipped a grain interface");
        if (!a && !step.beyond) continue;
        check(step.normal.dot(d) > 0, "interface normal points backwards");
        const auto surface = p + d*step.distance;
        const auto beyond = surface + d*1e-7;
        check(field.at(beyond) == step.beyond, "wrong material across grain face");
        const auto reverse = field.next(beyond, d.inverted(), step.beyond);
        check(reverse.beyond == a && std::abs(reverse.distance - 1e-7) < 1e-10 &&
              (step.normal + reverse.normal).length() < 1e-9, "asymmetric grain crossing");
        if (a && step.beyond)
        {
            check(std::abs(a->distance(surface) - step.beyond->distance(surface)) < 1e-11,
                  "contact did not split the overlap");
            ++contacts;
        }
        else ++caps;
    }
    PathRng::endSample();
    check(contacts && caps, "missing direct contacts or pore air");
    std::cout << "Grains: " << contacts << " reversible mineral contacts and " << caps << " pore crossings\n";
}

void mineralTest()
{
    const auto n = v3s::constY;
    const v3s oblique(std::sqrt(.75), .5, 0);
    GgxMaterial quartz{0, 0, 1.54};
    quartz.roughBoundary = true;
    const GgxBrdf boundary(quartz, Color(1), n, oblique);
    PathRng::beginSample(172, 23, 4);
    check(boundary.sampleExit().reflected, "expected total internal reflection against air");
    const auto pass = boundary.sampleExit(1.54);
    check(!pass.reflected && pass.weight == 1 && pass.direction == oblique.unit(),
          "matched quartz incorrectly reflected");
    const auto reverse = boundary.enter(GgxBrdf::EntryMode::SampleFresnel, 1.54);
    check(!reverse.reflected && reverse.weight == 1 && reverse.direction == pass.direction.inverted(),
          "matched return changed direction");
    const auto dense = boundary.enter(GgxBrdf::EntryMode::SampleFresnel, 1.95);
    check(dense.reflected, "missing TIR entering quartz from a denser mineral");
    const auto toDense = boundary.sampleExit(1.95);
    check(!toDense.reflected && std::abs(toDense.direction.x() - oblique.x()*1.54/1.95) < .005,
          "relative IOR was clamped");
    PathRng::endSample();
}

void halfSpaceTest(bool calibrated)
{
    // Place the centre of one mineral exactly on a flat crystal facet.
    // More than 60 mean free paths separate the probe from every other
    // interface, so a single scatter sees an index-matched half-space.
    auto bed = sandBed(1, Color(.74, .42, .17, 1));
    auto sand = *bed->shader()->ggx();
    sand.ior = calibrated ? QuartzPhase::hostIor : 1.54;
    sand.sandGrainSize = .04;
    sand.sandGrainRadius = .0224;
    if (calibrated) sand.sandOptics = &MineralOptics::quartzQS550();
    else sand.sandScatterDistance = .00015;
    const auto mfp = calibrated ? 1/sand.sandOptics->scattering[0] : sand.sandScatterDistance;
    bed->shader()->setGgx(sand);
    const auto id = SandPacking::site(2, 8, -2, sand.sandSeed);
    const v3s centre(2+SandPacking::jitter(id,0), 8+SandPacking::jitter(id,10), -2+SandPacking::jitter(id,20));
    const auto p = SandPacking::unrotate(centre)*sand.sandGrainSize;
    auto pose = Matrix44::identity44;
    pose.setOrigin(p - v3s(.25, .25, 0));
    MeshInstance chip(tetrahedron(), pose);
    chip.addSubsurfaceBed(bed);
    SandContact contact;
    check(!chip.subsurfaceExposed(p, &contact) && contact.bed, "half-space probe outside sand");
    const auto n = v3s::constMinusZ;
    const Collision hit(p, n, Color(1));
    GgxMaterial quartz{.23, 0, sand.ior};
    quartz.roughBoundary = quartz.subsurfaceSandReturn = true;
    constexpr unsigned count = 24000;
    unsigned singles = 0;
    v3s displacement = v3s::zero;
    RadianceSum total;
    for (unsigned i = 0; i < count; ++i)
    {
        PathRng::beginSample(5911, 876, i);
        Subsurface::SandStats stats;
        const Subsurface::RoughInterface face{chip, quartz, hit, n, &stats};
        Color weight(1);
        auto dir = n, resume = p;
        if (face.sampleBed(chip, contact, face.facing(dir), dir, weight, resume) && stats.scatterings == 1)
        {
            check(stats.direct == 1 && stats.returns == 1 && stats.neighbours == 0 &&
                  resume.z() > p.z() && dir.z() > 0, "invalid single-scattering return");
            total.add(weight);
            displacement += resume - p;
            ++singles;
        }
        PathRng::endSample();
    }
    // At normal incidence integral_0^1 mu/(1+mu) dmu / 2 =
    // (1-log(2))/2. Absorption multiplies this by sigma_s/sigma_t.
    const scalar theory = (1-std::log(2.))*.5;
    const auto pigment = sand.sandPigmentAt(p, bed->color());
    auto expected = [&](scalar channel) {
        const auto absorption = calibrated ? sand.sandOptics->absorption[0] :
            -std::log(channel)/(2*sand.sandGrainRadius);
        return theory/(1+absorption*mfp);
    };
    std::cout << "Slab single scatter " << scalar(singles)/count << " vs " << theory << '\n';
    check(std::abs(scalar(singles)/count - theory) < .009, "single-scattering reference mismatch");
    // Condition on a return to separate the much smaller absorption signal
    // from the variance of the Bernoulli return count.
    const auto conditional = total.mean(singles);
    check(std::abs(conditional.r()-expected(pigment.r())/theory) < .0005 &&
          std::abs(conditional.g()-expected(pigment.g())/theory) < .0005 &&
          std::abs(conditional.b()-expected(pigment.b())/theory) < .0005, "wrong mineral absorption");
    check(std::hypot(displacement.x(), displacement.y()) < singles * mfp * .05,
          "isotropic medium shows lateral drift");
}

// The straight-line limit makes it possible to prescribe the exact
// receiver and exit position without estimating any image pixels.
void connectedTest()
{
    auto bed = std::make_shared<TriangleMesh>();
    bed->open();
    for (auto p : {v3s(-1,0,-1), v3s(-1,0,1), v3s(1,0,1), v3s(1,0,-1)})
        bed->addVertexTransformed(p);
    bed->addTriangle(0,1,2).computeArea();
    bed->addTriangle(0,2,3).computeArea();
    bed->close();
    bed->updateBoundingBox();
    auto base = sandBed(1, Color(1))->shader();
    auto sand = *base->ggx();
    sand.sandGrainRadius = .0005;
    sand.sandSurfaceTransport = true;
    base->setGgx(sand);
    bed->setShader(base);
    bed->setColor(Color(.9, .7, .4, 1));

    auto cube = std::make_shared<TriangleMesh>();
    cube->open();
    for (int i = 0; i < 8; ++i)
        cube->addVertexTransformed(v3s(i&1, (i>>1)&1, (i>>2)&1));
    auto quad = [&](int i, int j, int k, int l) {
        cube->addTriangle(i,j,k).computeArea();
        cube->addTriangle(i,k,l).computeArea();
    };
    quad(0,4,6,2); quad(1,3,7,5); quad(0,1,5,4);
    quad(2,6,7,3); quad(0,2,3,1); quad(4,5,7,6);
    cube->close();
    cube->updateBoundingBox();
    auto place = [&](scalar x, scalar width, const Color &color) {
        const Matrix44 pose{width,0,0,0, 0,.01,0,0, 0,0,.01,0, x,-.005,0,1};
        auto chip = std::make_shared<MeshInstance>(cube, pose);
        auto shader = std::make_shared<Lambert>();
        GgxMaterial clear{.2, 0, 1};
        clear.roughBoundary = clear.subsurfaceSandReturn = true;
        clear.subsurfaceMeanFreePath = 1e12;
        shader->setGgx(clear);
        chip->setShader(shader);
        chip->setColor(color);
        chip->addSubsurfaceBed(bed);
        return chip;
    };
    auto a = place(0, .01, Color(.95));
    auto b = place(.012, .01, Color(.25, .5, .75, 1));
    const v3s p(.009, -.00225, .004);
    const auto d = v3s(1, .25, 0).unit();
    const v3s air(.018, 0, .004);
    Bvh index;
    index.addVisible(a);
    index.updateCache();
    Subsurface::SandStats stats;
    const Visible *receiver = nullptr;
    v3s point;
    Color energy;
    auto observe = [&](const Visible &surface, const Collision &hit, const v3s &travel, const Color &w,
                       const GgxBrdf &boundary, const GgxBrdf::BoundarySample &event) {
        check(!receiver && boundary.matchedExit() && !event.reflected && event.weight == 1 &&
              (event.direction-travel).length() < 1e-12, "invalid or repeated delta exit");
        receiver = &surface;
        point = hit.position();
        energy = w;
        PathRng::setBounce(9); // Simulate a recursive lighting estimate.
    };
    auto launch = [&] {
        PathRng::beginSample(948, 10, 0);
        PathRng::Scope branch(PathRng::kWalk);
        receiver = nullptr;
        stats = {};
        Color weight(1);
        Subsurface::RoughWalk walk{{a.get(), &*a->shader()->ggx(), a->color()}, &index, observe, &stats};
        walk.follow(p, d, weight);
        check(PathRng::bounce() == 0, "child lighting changed the walk bounce");
        PathRng::endSample();
        return walk.body;
    };
    launch();
    check(receiver == bed.get() && stats.surfaceExits == 1 && point.distance(air) < 1e-11,
          "chip path missed true sand exit");
    check(energy.r() <= 1 && energy.b() > 0, "invalid throughput to surface");
    const auto forward = energy;

    // Aim down the centre of the grain in cell (13, 8, -9) through
    // 0.22 mm of open air. Its first reflection must return straight
    // through the pore with F = ((1.5-1)/(1.5+1))^2, for every seed.
    {
        auto glass = sand;
        glass.ior = 1.5;
        base->setGgx(glass);
        const auto id = SandPacking::site(13,8,-9,glass.sandSeed);
        const auto centre = SandPacking::unrotate({13+SandPacking::jitter(id,0),
            8+SandPacking::jitter(id,10), -9+SandPacking::jitter(id,20)})*glass.sandGrainSize;
        const v3s entry(centre.x(),0,centre.z());
        SandContact contact;
        check(!a->subsurfaceExposed(entry-v3s::constY*.0001,&contact) && contact.bed == bed.get(),
              "missing pore at split test");
        for (unsigned i=0; i<32; ++i)
        {
            bool firstExit = true;
            auto inspect = [&](const Visible &solid, const Collision &hit, const v3s &travel,
                               const Color &w, const GgxBrdf &boundary, const auto &event) {
                if (!firstExit) return;
                firstExit = false;
                check(&solid == bed.get() && boundary.matchedExit() && !event.reflected &&
                      hit.position().distance(entry) < 1e-11 && travel.distance(v3s::constY) < 1e-10 &&
                      std::abs(w.r()-.04) < 1e-12, "incorrect Fresnel split at a sunlit pore");
            };
            PathRng::beginSample(271828, 3115, i);
            Subsurface::RoughWalk walk{{}, &index, inspect};
            walk.sun = v3s::constY;
            walk.sunSolidAngle = 5.563e-5;
            Color throughput(1);
            walk.fromSurface(*a,contact,v3s::constY.inverted(),throughput);
            PathRng::endSample();
            check(!firstExit, "explicit solar reflection disappeared");
        }
        base->setGgx(sand);
    }

    // Follow the reciprocal segment. Absorb at the first collision in A.
    SandContact reverse;
    check(!a->subsurfaceExposed(air-v3s::constY*.0001, &reverse) && reverse.bed == bed.get(),
          "missing sand entrance");
    auto frame = Subsurface::sandBoundary(reverse, v3s::constY, d);
    check(frame.indexMatched() && frame.evaluate(v3s::constY).projected.r() == 0,
          "opaque sand added on top of the walk");
    auto clear = *a->shader()->ggx();
    auto black = clear;
    black.subsurfaceMeanFreePath = 1e-6;
    a->shader()->setGgx(black);
    a->setColor(Color(0));
    receiver = nullptr;
    stats = {};
    PathRng::beginSample(21,17,42);
    Color weight(1);
    Subsurface::RoughWalk back{{}, &index, observe, &stats};
    back.fromSurface(*a, reverse, frame.enter().direction, weight);
    PathRng::endSample();
    check(stats.sandToChip == 1 && back.body.solid == a.get() && !receiver && weight.r() == 0,
          "surface launch did not use the receiving medium");
    a->shader()->setGgx(clear);
    a->setColor(Color(.95));

    index.addVisible(b);
    index.updateCache();
    const auto received = launch();
    check(stats.chipTransfers == 1 && receiver == b.get() && point.distance({.022,.001,.004}) < 1e-8,
          "did not leave through the second chip");
    check(received.material == &*b->shader()->ggx() && received.albedo.r() == .25 &&
          received.albedo.b() == .75 && energy.r() >= forward.r()-1e-10,
          "incorrect destination tint, medium or segment attenuation");
    b->shader()->setGgx(black);
    b->setColor(Color(0));
    launch();
    check(!receiver && stats.chipTransfers == 1, "black receiving crystal leaked light");
    auto gravel = place(.0105, .0005, Color(.5));
    gravel->setShader(std::make_shared<Lambert>());
    index.addVisible(gravel);
    index.updateCache();
    launch();
    check(!receiver && stats.chipTransfers == 0 && stats.blocked == 1,
          "light jumped through opaque gravel");

    // The measured sandy medium scatters over much shorter distances.
    // A narrow gap tests inter-chip transport without relying on a rare
    // multi-millimetre flight. Zero instance tints must not kill a walk.
    const auto near = place(.01005, .00045, Color(0));
    auto crystal = clear;
    crystal.subsurfaceMeanFreePath = 0;
    crystal.subsurfaceOptics = &MineralOptics::veinQuartz();
    crystal.ior = sand.ior = QuartzPhase::hostIor;
    a->shader()->setGgx(crystal);
    a->setColor(Color(0));
    near->shader()->setGgx(crystal);
    sand.sandOptics = &MineralOptics::quartzQS550();
    sand.sandGrainSize = .00031;
    sand.sandGrainRadius = .000155;
    base->setGgx(sand);
    Bvh pair;
    pair.addVisible(a);
    pair.addVisible(near);
    pair.updateCache();
    unsigned arrivals = 0, escapes = 0;
    auto detect = [&](const Visible &object, const Collision &, const v3s &, const Color &w,
                      const GgxBrdf &, const GgxBrdf::BoundarySample &event) {
        if (&object == near.get() && event.weight > 0 && !event.reflected && w.r() > 0)
            ++escapes;
    };
    for (unsigned i = 0; i < 2048; ++i)
    {
        PathRng::beginSample(512, 47, i);
        PathRng::Scope branch(PathRng::kWalk);
        Color w(1);
        stats = {};
        Subsurface::RoughWalk walk{{a.get(), &crystal, Color(0)}, &pair, detect, &stats};
        walk.follow({.00998, -.0001, .004}, d, w);
        if (stats.chipTransfers) ++arrivals;
        PathRng::endSample();
    }
    std::cout << "50 um gap: " << arrivals << " transfers, " << escapes << " escapes in 2048 paths\n";
    check(arrivals && escapes && escapes <= arrivals, "missing transport across a 50 um gap");

    sand.sandStain = &SandStain::limonite();
    base->setGgx(sand);
    // Reuse identical chip flights through a clean, then fully stained
    // support. Coating coverage must affect the physical walk itself.
    for (double cover : {0.,1.})
    {
        base->sandStainMap = stainMap({cover,cover,cover,cover});
        unsigned stained = 0;
        for (unsigned i = 0; i < 128; ++i)
        {
            PathRng::beginSample(709, 47, i);
            PathRng::Scope branch(PathRng::kWalk);
            Color w(1);
            stats = {};
            Subsurface::RoughWalk walk{{a.get(), &crystal, Color(0)}, &pair, detect, &stats};
            walk.follow({.00998, -.0001, .004}, d, w);
            if (walk.pigmentMetres.value() > 0) ++stained;
            PathRng::endSample();
        }
        check((stained > 0) == (cover > 0), "mapped fraction missing in the grain walk");
    }
    base->sandStainMap.reset();
    for (unsigned nm : {450u,550u,650u})
    {
        SpectralPath::Scope band(SpectralPath::at(nm));
        arrivals = escapes = 0;
        unsigned coatings = 0;
        for (unsigned i = 0; i < 1024; ++i)
        {
            PathRng::beginSample(709, 47, i);
            PathRng::Scope branch(PathRng::kWalk);
            Color w(1);
            stats = {};
            Subsurface::RoughWalk walk{{a.get(), &crystal, Color(0)}, &pair, detect, &stats};
            walk.follow({.00998, -.0001, .004}, d, w);
            if (stats.chipTransfers) ++arrivals;
            if (stats.shellMetres.value() > 0) ++coatings;
            check(w.r() == w.g() && w.r() == w.b() && walk.pigmentMetres.value() == 0 &&
                  SpectralPath::current()->nm == nm, "spectral chip transfer fell back to RGB");
            PathRng::endSample();
        }
        check(arrivals && escapes && coatings, "missing spectral chip transfers or coating encounters");
        std::cout << "Spectral gap " << nm << " nm: " << arrivals << " transfers, " << escapes
                  << " escapes, " << coatings << " paths through coatings\n";
    }
}

// Follow a unit-weight probe from an exposed facet until absorption or
// escape. The same boundary code drives the integrator, without lighting.
Color escapedWeight(const MeshInstance &chip, const v3s &p, const v3s &n,
                    unsigned sample, bool allowReturn, Subsurface::SandStats *stats = nullptr)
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
            [&](const Collision &hit, const v3s &outward, v3s &dir, Color &throughput, v3s &resume) {
                const Subsurface::RoughInterface face{chip, medium, hit, outward, stats};
                const auto old = resume;
                const bool continuing = face.interact(&chip, dir, throughput, resume, [&](const auto &, const auto &event) {
                    check(chip.subsurfaceExposed(hit.position()), "buried exit sampled the exterior");
                    if (!event.reflected && event.weight > 0) result = throughput * event.weight;
                });
                if (continuing)
                {
                    if (resume == old) check(dir.dot(outward) < 0, "continuation escaped");
                    else
                    {
                        // The displaced restart must be inside this convex chip.
                        const auto q = chip.materialPosition(resume);
                        for (const auto &tri : chip.source().triangles())
                            check(tri.normal().dot(q - tri.p1) <= 1e-10, "restart outside quartz");
                    }
                    for (const auto c : {throughput.r(), throughput.g(), throughput.b()})
                        check(c >= 0 && std::isfinite(c), "invalid interior throughput");
                }
                return continuing;
            });
    PathRng::endSample();
    return result;
}

// Real inter-instance and surface walks use the exact placement index.
// Observe outgoing directions and weights only, without sampling lights.
struct ConnectedProbes
{
    Subsurface::SandStats crystals, surface;
    RadianceSum bedPower;
    unsigned paths = 0, terrain = 0, firstPores = 0, firstMinerals = 0;

    void run(const MeshInstance &chip, const v3s &p, const v3s &n, const Scene &scene, bool surfaceOnly = false)
    {
        const auto *accel = scene.sandAccel();
        check(accel && accel->visibles().size() == 9939, "missing placements in sand BVH");
        const auto &medium = *chip.shader()->ggx();
        const GgxBrdf entry(medium, chip.color(), n, n, p, &chip, 0, &n);
        auto inspect = [&](const Visible &object, const Collision &hit, const v3s &dir, const Color &weight,
                           const GgxBrdf &boundary, const GgxBrdf::BoundarySample &event) {
            for (scalar c : {weight.r(), weight.g(), weight.b()})
                check(c >= 0 && std::isfinite(c), "invalid exit throughput");
            if (SpectralPath::current())
                check(weight.r() == weight.g() && weight.r() == weight.b(), "RGB pigment in spectral walk");
            if (auto *bed = dynamic_cast<const TriangleMesh *>(&object))
            {
                const auto *support = scene.sandSupport(bed);
                check(support && support->subsurfaceExposed(hit.position()+v3s::constY*1e-9) &&
                      boundary.surfaceNormal().dot(dir) > 0, "invalid air boundary");
                if (boundary.matchedExit())
                    check(!event.reflected && event.weight == 1 && (event.direction-dir).length() < 1e-10,
                          "a pore bent the sampled direction");
            }
            else check(dynamic_cast<const MeshInstance &>(object).subsurfaceExposed(hit.position()),
                       "buried chip saw external light");
            if (!event.reflected && event.weight > 0 && !boundary.matchedExit())
            {
                const auto e = boundary.evaluate(event.direction);
                check(e.pdf > 0 && std::abs(e.projected.r()/e.pdf - event.weight) < 1e-7,
                      "wrong rough exit density");
            }
        };
        for (unsigned i = 0; !surfaceOnly && i < 64; ++i, ++paths)
        {
            PathRng::beginSample(128, 43, paths);
            PathRng::Scope branch(PathRng::kWalk);
            const auto initial = entry.enter();
            Color weight(initial.weight);
            Subsurface::RoughWalk walk{{&chip, &medium, entry.albedo()}, accel, inspect, &crystals};
            if (initial.weight > 0)
                walk.follow(Subsurface::inside(p, n), initial.direction, weight);
            PathRng::endSample();
        }
        // Launch at the ground immediately outside the positive X edge.
        const auto &box = chip.bounds();
        SandContact contact;
        if (chip.subsurfaceExposed({box.maxX()+.0001, box.minY()-.05, (box.minZ()+box.maxZ())*.5}, &contact)
            || !contact.bed) return;
        // The two dune fields can overlap. Resolve the exposed one.
        for (const auto &candidate : chip.subsurfaceBeds())
        {
            const auto x = contact.projection.position();
            Collision above;
            const Ray down({x.x(), candidate->bounds().maxY()+.01, x.z()}, v3s::constMinusY, VisionType::kInterior);
            if (candidate->throwRay(down, above) && above.position().y() > x.y())
                contact = {candidate.get(), candidate->shader().get(), above};
        }
        const auto *support = scene.sandSupport(contact.bed);
        check(support, "no shared surface support");
        const auto &tri = contact.bed->triangles().at(contact.projection.m_primitiveId);
        const auto normal = (tri.p2-tri.p1).cross(tri.p3-tri.p1).unit();
        const auto frame = Subsurface::sandBoundary(contact, normal, normal);
        if (frame.indexMatched()) ++firstPores;
        else ++firstMinerals;
        auto inspectSurface = [&](const Visible &object, const Collision &hit, const v3s &dir, const Color &weight,
                                  const GgxBrdf &boundary, const GgxBrdf::BoundarySample &event) {
            inspect(object, hit, dir, weight, boundary, event);
            if (!event.reflected && event.weight > 0)
                bedPower.add(weight*event.weight);
        };
        for (unsigned i = 0; i < 16; ++i, ++terrain)
        {
            PathRng::beginSample(128, 77, terrain);
            PathRng::Scope branch(PathRng::kWalk);
            const auto initial = frame.enter();
            Color weight(initial.weight);
            Subsurface::RoughWalk walk{{}, accel, inspectSurface, &surface};
            if (initial.weight > 0) walk.fromSurface(*support, contact, initial.direction, weight);
            PathRng::endSample();
        }
    }
};

struct ProbeCounts
{
    unsigned pairs = 0, recovered = 0;
    Color returned{0};
    Subsurface::SandStats stats;
    unsigned escapedAfterTransfer = 0;

    static std::pair<v3s, v3s> exposedFacet(const MeshInstance &chip)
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
        return {top, n};
    }

    void probe(const MeshInstance &chip, bool packed, ConnectedProbes &connected, const Scene &scene)
    {
        const auto [top, n] = exposedFacet(chip);
        if (packed) connected.run(chip, top, n, scene);
        for (unsigned i = 0; i < 16; ++i, ++pairs)
        {
            if (packed)
            {
                const auto before = stats.multiGrainReturns;
                const auto result = escapedWeight(chip, top, n, pairs, true, &stats);
                if (before != stats.multiGrainReturns && result.r() > 0)
                {
                    ++escapedAfterTransfer;
                    returned += result;
                }
                continue;
            }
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
    // A deliberately conditioned probe of two nearby real chips. This is
    // a connectivity check, not a frequency estimate for the whole scene.
    void closePair(bool requireTransfer)
    {
        const auto a = std::static_pointer_cast<MeshInstance>(m_nodeDB->getNodeByName("stone1869")->node());
        const auto b = std::static_pointer_cast<MeshInstance>(m_nodeDB->getNodeByName("stone1942")->node());
        struct Site { v3s p, n; const TriangleMesh *bed; };
        auto sites = [](const MeshInstance &chip) {
            std::vector<Site> points;
            for (const auto &t : chip.source().triangles())
                for (auto v : {t.p1,t.p2,t.p3})
                {
                    const auto p = chip.transform().transformPoint(v*.85 + (t.p1+t.p2+t.p3)*.05);
                    SandContact contact;
                    if (!chip.subsurfaceExposed(p, &contact) && contact.bed)
                        points.push_back({p, chip.worldNormal(t.normal()).unit(), contact.bed});
                }
            return points;
        };
        const auto destinations = sites(*b);
        std::vector<std::pair<Site, v3s>> probes;
        scalar gap = std::numeric_limits<scalar>::infinity();
        for (auto s : sites(*a))
            for (auto t : destinations)
            {
                if (s.bed != t.bed) continue;
                gap = std::min(gap, s.p.distance(t.p));
                const auto d = (t.p-s.p).unit();
                if (s.n.dot(d) > .3 && t.n.dot(d) < -.3 && s.p.distance(t.p) < .009)
                    probes.emplace_back(s,d);
            }
        check(!probes.empty(), "missing facing facets on the close pair");
        unsigned transfers = 0, reached = 0, escaped = 0;
        constexpr unsigned count = 8192;
        for (unsigned i = 0; i < count; ++i)
        {
            const auto &[s, d] = probes[i % probes.size()];
            PathRng::beginSample(817, 9, i);
            PathRng::Scope branch(PathRng::kWalk);
            Color weight(1);
            Subsurface::SandStats stats;
            auto inspect = [&](const Visible &object, const Collision &, const v3s &, const Color &w,
                               const GgxBrdf &, const GgxBrdf::BoundarySample &event) {
                if (&object == b.get() && event.weight > 0 && !event.reflected && w.r() > 0) ++escaped;
            };
            Subsurface::RoughWalk path{{a.get(), &*a->shader()->ggx(), a->color()}, sandAccel(), inspect, &stats};
            path.follow(Subsurface::inside(s.p,s.n), d, weight);
            if (stats.chipTransfers) ++transfers;
            if (stats.chipTransfers && path.body.solid == b.get()) ++reached;
            PathRng::endSample();
        }
        std::cout << "Close pair: nearest sampled sites " << gap*1000 << " mm, " << count << " targeted probes, "
                  << transfers << " with transfers, " << reached << " ended in chip B, " << escaped
                  << " transmitted through its exposed facets\n";
        // The calibrated medium can extinguish all transfers across this
        // relatively wide gap. Require connectivity in the legacy control.
        if (requireTransfer)
            check(reached && escaped, "no path between the actual buried chips");
    }

    MaterialScene() : Scene(std::make_shared<ImageProperties>(3840,2160), "bvh")
    {
        std::string path = std::string(VXR_SOURCE_DIR) + "/scenes/brutalist/fallen-quartz.vx";
        FileUtils::path = FileUtils::removeLastFileOnRoute(path);
        m_nodeDB = std::make_shared<SceneParser>(path);
        check(m_nodeDB->procesScene() == VS::kSuccess, "quartz scene parse failed");
        const auto cam = m_nodeDB->getNodeByName("persp");
        const auto cameraSettings = cam->attributes();
        auto settings = cameraSettings;
        settings.erase(std::remove_if(settings.begin(),settings.end(),
            [](const Attribute &a) { return a.first == "spectralTransport"; }), settings.end());
        cam->setAttributes(settings);
        buildCameras();
        check(!camera()->spectralTransport(), "legacy camera enabled spectral transport");
        for (const char *invalid : {"spectralTransport = 2", "lensGhosts = 1", "splitPower = 2"})
        {
            auto bad = settings;
            bad.push_back(m_nodeDB->parseAttribute(invalid));
            cam->setAttributes(bad);
            bool rejected = false;
            try { buildCameras(); }
            catch (const std::invalid_argument &) { rejected = true; }
            check(rejected, "invalid controls on a legacy camera");
        }
        cam->setAttributes(cameraSettings);
        buildCameras();
        check(camera()->spectralTransport() && camera()->hasTriplet(), "missing Fallen Quartz physical camera");
        buildDefaultShader();
        const auto bed = m_nodeDB->getNodeByName("quartz");
        const auto original = bed->attributes();
        for (const char *invalid : {"sandGrainRadius = -1", "sandGrainRadius = 0.00071",
                                    "sandSurfaceTransport = 1", "sandSurfaceTransport = 2",
                                    "sandScatterDistance = 0.002"})
        {
            bed->setAttributes({m_nodeDB->parseAttribute("sandGrainSize = 0.001"),
                                m_nodeDB->parseAttribute(invalid)});
            bool rejected = false;
            try { buildShaders(); }
            catch (const std::invalid_argument &e)
            {
                rejected = std::string(e.what()).find("sand") != std::string::npos;
            }
            check(rejected, "invalid grain geometry or scattering distance accepted");
        }
        for (const auto &setting : std::vector<std::vector<const char *>>{
                {"subsurfaceOptics = \"unknown\"", "roughBoundary = 1"},
                {"subsurfaceOptics = \"veinQuartz\""},
                {"subsurfaceOptics = \"veinQuartz\"", "roughBoundary = 1", "subsurfaceMeanFreePath = 0.002"},
                {"subsurfaceOptics = \"veinQuartz\"", "roughBoundary = 1", "subsurfaceAnisotropy = 0.35"},
                {"subsurfaceOptics = \"veinQuartz\"", "roughBoundary = 1", "ior = 1.4"},
                {"sandOptics = \"quartzQS550\"", "sandGrainSize = 0.001", "sandGrainRadius = 0.0005"},
                {"sandStain = \"limonite\"", "sandGrainSize = 0.001", "sandGrainRadius = 0.0005",
                 "sandSurfaceTransport = 1"},
                {"sandStain = \"unknown\"", "sandOptics = \"quartzQS550\"", "sandGrainSize = 0.001",
                 "sandGrainRadius = 0.0005", "sandSurfaceTransport = 1"},
                {"sandStainMap = \"field.vxh\""},
                {"sandStainOrigin = 0 0", "sandStainSize = 1 1"},
                {"sandOptics = \"quartzQS550\"", "sandGrainSize = 0.001", "sandGrainRadius = 0.0005",
                 "sandSurfaceTransport = 1", "sandScatterDistance = 0.001"}})
        {
            std::vector<Attribute> attrs;
            for (const auto *key : setting) attrs.push_back(m_nodeDB->parseAttribute(key));
            bed->setAttributes(attrs);
            bool rejected = false;
            try { buildShaders(); }
            catch (const std::invalid_argument &) { rejected = true; }
            check(rejected, "invalid or double-counted mineral optics");
        }
        bed->setAttributes(original);
        buildShaders();
        buildGeometries(1);
    }

    void checkOptics()
    {
        // The specialty probe camera aims at the last face of grit-7.ply
        // (vertices 12,13,14). Check its actual clearance to the dunes and
        // neighbouring chips with centre-field pupil samples only.
        const auto target = std::static_pointer_cast<MeshInstance>(m_nodeDB->getNodeByName("stone1869")->node());
        const auto &tri = target->source().triangles().back();
        const auto centre = target->transform().transformPoint((tri.p1+tri.p2+tri.p3)/3.);
        check(target->subsurfaceExposed(centre), "probe target is buried");
        const auto axis = v3s(.28,-.7,1).unit();
        const auto right = v3s::constY.cross(axis).unit(), up = axis.cross(right);
        auto orient = [&](const v3s &p) { return right*p.x()+up*p.y()+axis*p.z(); };
        TripletLens::Settings settings;
        settings.specialty = "probe";
        settings.sensorWidth = 6;
        settings.stopDiameter = 1.4;
        settings.mmPerUnit = 1000;
        settings.blades = 0;
        const TripletLens lens(settings,.242);
        for (unsigned nm : {450u,550u,650u})
        {
            unsigned reached = 0;
            for (unsigned i = 0; i < 128; ++i)
            {
                const auto s = lens.trace(0,0,(i+.5)/128,((i*73)%128+.5)/128,nm);
                if (!s.weight) continue;
                const auto start = centre-axis*.242+orient(s.origin)/1000;
                const Ray ray(start,orient(s.direction),VisionType::kOpaque);
                Collision hit;
                check(sandAccel()->throwRay(ray,hit) && hit.m_geo == target.get(),
                      "probe optical axis obstructed by another placement");
                for (const auto &bed : target->subsurfaceBeds())
                {
                    Collision surface;
                    check(!bed->throwRay(ray,surface) ||
                          start.distance(surface.position()) > start.distance(hit.position()),
                          "probe optical axis obstructed by sand");
                }
                ++reached;
            }
            check(reached > 100, "probe centre is heavily vignetted");
            std::cout << "Probe target " << nm << " nm: " << reached << "/128 rays reached stone1869\n";
        }

        const auto sand = std::static_pointer_cast<Shader>(m_nodeDB->getNodeByName("quartz")->node());
        const auto quartz = std::static_pointer_cast<Shader>(m_nodeDB->getNodeByName("milkyQuartz")->node());
        auto bed = *sand->ggx(), chip = *quartz->ggx();
        check(bed.sandOptics == &MineralOptics::quartzQS550() && bed.sandSurfaceTransport &&
              bed.sandStain == &SandStain::limonite() &&
              bed.sandGrainSize == .00031 && bed.sandGrainRadius == .000155 && bed.ior == 1.542 &&
              bed.sandScatterDistance == 0, "missing QS profile");
        check(chip.subsurfaceOptics == &MineralOptics::veinQuartz() && chip.hasSubsurface() &&
              chip.subsurfaceMeanFreePath == 0 && chip.ior == bed.ior && chip.roughBoundary &&
              chip.subsurfaceSandReturn, "missing inclusion profile");
        const auto guide = Subsurface::guide(chip, Color(0), v3s::zero);
        check(guide.r() > 0 && guide.r() < 1 && guide.r() == chip.subsurfaceOptics->guide().r(),
              "mineral guide used instance tint");

        SandPacking::Packing field{bed.sandGrainRadius/bed.sandGrainSize, bed.sandSeed};
        PathRng::beginSample(78, 11, 0);
        unsigned pores = 0;
        for (unsigned i = 0; i < 100000; ++i)
            if (!field.at({MU::getRand(100), MU::getRand(100), MU::getRand(100)})) ++pores;
        PathRng::endSample();
        check(std::abs(pores/100000. - .5) < .01, "QS packing porosity");

        auto measure = [&](bool surfaceOnly, bool spectral = false) {
            ConnectedProbes probe;
            unsigned site = 0;
            for (const auto &node : m_nodeDB->getNodesByType("vxInstance"))
            {
                if (!node->attribute("subsurfaceBed") || node->name().find("stone") != 0) continue;
                const auto instance = std::static_pointer_cast<MeshInstance>(node->node());
                const auto [p,n] = ProbeCounts::exposedFacet(*instance);
                std::optional<SpectralPath::Scope> band;
                if (spectral) band.emplace(SpectralPath::at(450 + 100*(site++ % 3)));
                probe.run(*instance, p, n, *this, surfaceOnly);
            }
            return probe;
        };
        const auto probe = measure(false);
        std::cout << "Calibrated: porosity " << pores/100000. << ", " << probe.paths << " chip probes, "
                  << probe.crystals.surfaceExits << " sand exits, " << probe.terrain << " bed probes, "
                  << probe.surface.sandToChip << " chip entries\n";
        check(probe.paths == 321*64 && probe.crystals.surfaceExits && probe.surface.sandToChip &&
              probe.surface.scatterings && probe.surface.surfaceExits, "incomplete mineral transport");
        closePair(false);

        const auto spectral = measure(false, true);
        check(spectral.paths == probe.paths && spectral.terrain == probe.terrain &&
              spectral.crystals.surfaceExits && spectral.surface.sandToChip &&
              spectral.crystals.shellMetres.value() > 0 && spectral.surface.shellMetres.value() > 0,
              "missing spectral transport between chips and stained bed");
        std::cout << "Spectral Fallen Quartz: " << spectral.paths << " chip launches, "
                  << spectral.crystals.surfaceExits << " sand exits, " << spectral.terrain
                  << " bed launches, " << spectral.surface.sandToChip << " chip entries\n";

        // Same sites and random draws. Only the outgoing spectrum changes.
        bed.sandStain = nullptr;
        sand->setGgx(bed);
        const auto control = measure(true);
        check(control.terrain == probe.terrain && control.surface.surfaceExits == probe.surface.surfaceExits &&
              control.surface.sandToChip == probe.surface.sandToChip &&
              control.surface.scatterings == probe.surface.scatterings, "staining changed the trajectories");
        const auto coated = probe.bedPower.value(), base = control.bedPower.value();
        const auto r = coated.r()/base.r(), g = coated.g()/base.g(), b = coated.b()/base.b();
        check(1 > r && r > g && g > b && b > 0, "missing selective absorption at bed exits");
        std::cout << "Stain relative exit weights on Fallen Quartz: " << r << ' ' << g << ' ' << b << '\n';

        // Re-run the original contact, neighbourhood and close-pair controls
        // on the very same mesh instances with the previous optical settings.
        chip.subsurfaceOptics = nullptr;
        chip.subsurfaceMeanFreePath = .0024;
        chip.subsurfaceAnisotropy = .35;
        chip.subsurfaceDensityVariation = .38;
        chip.subsurfaceAbsorptionVariation = .18;
        chip.subsurfaceScale = .28;
        chip.subsurfaceSeed = 407;
        quartz->setGgx(chip);
        std::cout << "Legacy chip walk with QS550 bed\n";
        closePair(false);
        bed.sandOptics = nullptr;
        chip.ior = bed.ior = 1.54;
        bed.sandGrainSize = .0015;
        bed.sandGrainRadius = .00084;
        bed.sandScatterDistance = .003;
        sand->setGgx(bed);
        quartz->setGgx(chip);
        std::cout << "Legacy optical controls\n";
    }

    GgxMaterial checkChips()
    {
        unsigned floor = 0, rim = 0, sandRim = 0, solidRim = 0;
        ProbeCounts probes, packed;
        ConnectedProbes connected;
        const auto bed = std::static_pointer_cast<Shader>(m_nodeDB->getNodeByName("quartz")->node());
        const auto original = *bed->ggx();
        check(original.sandGrainRadius == .00084 && original.sandScatterDistance == .003 &&
              original.sandSurfaceTransport, "missing packing");
        auto local = original;
        local.sandGrainRadius = local.sandScatterDistance = 0;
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
                bed->setGgx(local);
                probes.probe(*chip, false, connected, *this);
                bed->setGgx(original);
                packed.probe(*chip, true, connected, *this);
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
        const auto &c = connected.crystals;
        const auto &sfc = connected.surface;
        std::cout << "Connected: " << connected.paths << " chip probes, " << c.chipTransfers
                  << " transfers, " << c.surfaceExits << " surface exits, " << c.surfaceReflections
                  << " reflections, " << c.blocked << " blocked\n";
        std::cout << "Surface: " << connected.terrain << " probes at " << connected.firstMinerals
                  << " mineral and " << connected.firstPores << " pore sites, " << sfc.sandToChip
                  << " chip entries, " << sfc.surfaceExits << " sand exits\n";
        check(c.surfaceExits && c.surfaceReflections && connected.firstMinerals && connected.firstPores &&
              sfc.surfaceExits && sfc.sandToChip, "missing connected surface transport");
        std::cout << "Bed contacts on Venus (vertices): " << sandRim << " chips touch sand, "
                  << solidRim << " touch copper\n";
        check(solidRim && sandRim, "lost copper or deposit contacts");
        std::cout << "Returned " << probes.recovered << " additional paths in " << probes.pairs
                  << " paired floor probes\n";
        check(probes.pairs == 16*floor && probes.recovered && probes.returned.r() > probes.returned.b() &&
              probes.returned.b() > 0, "no warm through-crystal return");
        const auto &s = packed.stats;
        std::cout << "Packing: " << s.direct << " direct, " << s.pores << " pore transmissions, "
                  << s.neighbours << " grain changes, " << s.scatterings << " bulk scatters, "
                  << s.returns << " returns, " << s.multiGrainReturns << " across grains, "
                  << packed.escapedAfterTransfer << " escaped after transfer, max displacement "
                  << s.longestReturn*1000 << " mm\n";
        check(s.direct && s.pores && s.neighbours && s.scatterings && s.multiGrainReturns &&
              s.longestReturn > original.sandGrainSize && packed.escapedAfterTransfer &&
              packed.returned.r() > packed.returned.b() && packed.returned.b() > 0,
              "missing lateral transport in the scene");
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
                [&](const Collision &hit, const v3s &outward, v3s &dir, Color &throughput, v3s &) {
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

int main(int argc, char **argv)
{
    try
    {
        GeoGrid::setBackend(MeshBackend::kBvh);
        PathRng::setEnabled(true);
        if (argc == 2 && std::string(argv[1]) == "--fit-spectral-sand")
        {
            const auto index = MineralOptics::quartzIor(550);
            const auto &old = MineralOptics::quartzQS550();
            const auto before = QuartzSandFit::check(old.absorption[0],old.scattering[0],index);
            const auto fit = QuartzSandFit::fit(index);
            const auto after = QuartzSandFit::check(fit.absorption,fit.scattering,index);
            std::cout << std::setprecision(16) << "QS550 at n=" << index << ", rates per metre: "
                      << fit.absorption << " absorption, " << fit.scattering << " scattering\n"
                      << "Held-out albedo and cosine before " << before.albedo << " " << before.cosine
                      << ", after " << after.albedo << " " << after.cosine << '\n';
            return 0;
        }
        if (argc == 2 && std::string(argv[1]) == "--spectral-bed")
        {
            sandStainTest(false, 400000);
            return 0;
        }
        if (argc == 2 && std::string(argv[1]) == "--fit-stain")
        {
            std::cout << std::setprecision(13);
            sandStainTest(true);
            return 0;
        }
        if (argc == 2 && std::string(argv[1]) == "--fit-sand")
        {
            const auto fit = QuartzSandFit::fit();
            std::cout << std::setprecision(16) << "QS550 fitted rates per metre: "
                      << fit.absorption << " absorption, " << fit.scattering << " scattering\n";
            return 0;
        }
        opticsTest();
        spectralMineralTest();
        spectralPathTest();
        sandSamplingTest();
        sandFitTest();
        stainOpticsTest();
        sandStainTest(false);
        sandStainTest(false, 10000);
        flightTest(.002);
        flightTest(.004);
        bedSyntaxTest();
        stainMapTest();
        for (auto mode : {MeshBackend::kRef, MeshBackend::kCsr, MeshBackend::kBvh})
            bedTest(mode);
        returnTest();
        packingTest();
        mineralTest();
        halfSpaceTest(false);
        halfSpaceTest(true);
        connectedTest();
        MaterialScene scene;
        scene.checkOptics();
        boundaryTest(scene.checkChips());
        scene.closePair(true);
        std::cout << "Quartz transport checks passed\n";
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
