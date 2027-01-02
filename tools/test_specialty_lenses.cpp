// Trace pupil bundles through the camera only. No image, scene visibility,
// lighting or renderer entry point. Run from the repository root.
#include "TripletLens.h"
#include "CompensatedSum.h"
#include "Scene.h"
#include "SpectralPath.h"
#include "PathRng.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>

using namespace vxCore;
namespace fs = std::filesystem;

namespace
{
void check(bool ok, const std::string &message)
{
    if (!ok) throw std::runtime_error(message);
}

struct Setup
{
    fs::path source;
    SceneParser scene;

    explicit Setup(const fs::path &path) : source(path), scene(path.string())
    {
        check(scene.procesScene() == VS::kSuccess, "Cannot parse " + path.string());
    }

    auto node(const std::string &name)
    {
        const auto n = scene.getNodeByName(name);
        check(bool(n), "Missing scene target " + name);
        return n;
    }

    // Read one landmark from a tracked ASCII PLY without building the mesh.
    v3s vertex(const std::string &name, unsigned index)
    {
        const auto item = node(name);
        const auto mesh = item->attribute("source") ? node(item->getString("source")) : item;
        std::ifstream file(source.parent_path()/mesh->getString("filePath"));
        std::string line;
        unsigned count = 0;
        while (std::getline(file, line) && line != "end_header")
            if (line.find("element vertex ") == 0) count = std::stoul(line.substr(15));
        check(count > index && file.good(), "Missing landmark in " + name);
        for (unsigned i = 0; i < index; ++i) std::getline(file, line);
        scalar x, y, z;
        check(bool(file >> x >> y >> z), "Invalid landmark in " + name);
        return item->getMatrix("transform").transformPoint({x,y,z});
    }
};

// Camera.cpp maps lens +Z onto the historical local (+X,+Z) diagonal.
struct Pose
{
    v3s eye, axis, across, up;
    Pose(v3s position, v3s direction) : eye(position), axis(direction.unit()),
         across(v3s::constY.cross(axis).unit()), up(axis.cross(across)) {}

    v3s local(const v3s &point, scalar mmPerUnit) const
    {
        const auto p = (point-eye)*mmPerUnit;
        return {p.dot(across), p.dot(up), p.dot(axis)};
    }
};

// Build only the camera from the exported scene. This exercises the actual
// parser without initializing geometry, images, lights or a render process.
struct VerifyCamera : Scene
{
    explicit VerifyCamera(const fs::path &file) : Scene(std::make_shared<ImageProperties>(3840,2160), "bvh")
    {
        m_nodeDB = std::make_shared<SceneParser>(file.string());
        check(m_nodeDB->procesScene() == VS::kSuccess, "Failed to read exported scene");
        buildCameras();
        check(camera() && camera()->hasTriplet() && camera()->spectralTransport(),
              "Missing spectral camera in " + file.string());
    }
};

// Optional scene export keeps every object and the existing HDRI, changing
// the camera and capping the worker count. Preserve input locations when
// writing the variant into another directory.
void exportScene(const Setup &set, const fs::path &directory, const Pose &pose,
                 const TripletLens::Settings &s, scalar focus)
{
    if (directory.empty()) return;
    std::ifstream in(set.source);
    const auto file = directory/(set.source.stem().string()+"-"+s.specialty+".vx");
    check(!fs::exists(file), "Refusing to overwrite " + file.string());
    fs::create_directories(directory);
    std::ofstream out(file);
    out << std::setprecision(17);
    const std::regex asset(R"re((\s*(?:filePath|imagePath|densityFile|albedoMap|roughnessMap) = ")([^"]+)")re");
    std::string line;
    unsigned cameras = 0;
    while (std::getline(in,line))
    {
        if (line == "type = \"vxCamera\"")
        {
            ++cameras;
            out << line << "\nactive = \"true\"\n    transform = [";
            auto row = [&](const v3s &v){ out << v.x() << ' ' << v.y() << ' ' << v.z() << ' '; };
            row((pose.axis+pose.across)*std::sqrt(.5)); out << "0 ";
            row(pose.up); out << "0 ";
            row((pose.axis-pose.across)*std::sqrt(.5)); out << "0 ";
            row(pose.eye);
            out << "1]\n    pixelFilter = \"box\"\n    spectralTransport = 1\n"
                << "    lensModel = \"" << s.specialty << "\"\n"
                << "    lensMmPerUnit = " << s.mmPerUnit << "\n    sensorWidthMM = " << s.sensorWidth
                << "\n    stopDiameterMM = " << s.stopDiameter << "\n    apertureBlades = " << s.blades
                << "\n    sensorGain = " << s.exposure << "\n    focusDistance = " << focus/s.mmPerUnit;
            if (s.specialty == "splitDiopter")
                out << "\n    splitPower = " << s.splitPower << "\n    splitRotation = " << s.splitRotation;
            out << "\n    lensSize = 0\n    horizontalAperture = " << 2*std::atan(std::tan(.9)*9/16)
                << "\n    verticalAperture = 1.8\n"
                   "    focalLength = 2.58\n    pixelRadius = 1\n}\n";
            while (std::getline(in,line) && line != "}") {}
            continue;
        }
        std::smatch m;
        if (line.find("numThreads = ") != std::string::npos) line = "    numThreads = 2";
        if (line.find('"') != std::string::npos && std::regex_match(line, m, asset))
        {
            const auto target = fs::absolute(set.source.parent_path()/m[2].str()).lexically_normal();
            line = m[1].str()+target.lexically_relative(fs::absolute(directory)).generic_string()+'"';
        }
        out << line << '\n';
    }
    out.close();
    check(in.eof() && out.good() && cameras == 1, "Failed to export " + file.string());
    VerifyCamera verify(file);
    // At a known film location, compare the parsed camera's world ray
    // with a fresh prescription and the same four deterministic draws.
    const TripletLens lens(s,focus/s.mmPerUnit);
    auto world = [&](const v3s &v) { return pose.across*v.x()+pose.up*v.y()+pose.axis*v.z(); };
    for (unsigned nm : {450u, 550u, 650u})
    {
        SpectralPath::Scope band(SpectralPath::at(nm));
        Sampler sampler(1);
        scalar importance = 0;
        PathRng::beginSample(761,429,0);
        const auto ray = verify.camera()->ray({.35,.7},sampler,&importance);
        PathRng::endSample();
        PathRng::beginSample(761,429,0);
        const auto jitter = MU::getRand2d(1);
        const auto u = MU::getRand();
        const auto ref = lens.trace(s.sensorWidth*(.2+jitter.y()/3840),
                                    s.sensorWidth*(-.15+jitter.x()/2160)*9/16,u,MU::getRand(),nm);
        PathRng::endSample();
        check(ref.weight > 0 && std::abs(importance/ref.weight-1) < 1e-11 &&
              ray.origin().distance(pose.eye+world(ref.origin)/s.mmPerUnit) < 1e-11 &&
              ray.direction().distance(world(ref.direction)) < 1e-11,
              "Exported camera changed optical path for " + s.specialty);
    }
    std::cout << "Wrote " << file.string() << '\n';
}

v3s intersect(const TripletLens::Sample &ray, scalar z)
{
    check(ray.direction.z() > 0 && ray.origin.z() < z &&
          std::abs(ray.direction.length()-1) < 1e-10, "Invalid subject ray");
    return ray.origin+ray.direction*((z-ray.origin.z())/ray.direction.z());
}

struct Spot
{
    scalar x, y, rmsX, rmsY, throughput;
    scalar radius() const { return std::hypot(rmsX,rmsY); }
};

// Measure the bundle at an object-space plane, in millimetres. A blocked
// ray contributes zero to throughput and nothing to the weighted moments.
Spot spot(const TripletLens &lens, scalar x, scalar y, scalar z, scalar nm = 0)
{
    CompensatedSum w, wx, wy, xx, yy;
    constexpr unsigned n = 48;
    for (unsigned i = 0; i < n; ++i)
        for (unsigned j = 0; j < n; ++j)
        {
            const auto ray = lens.trace(x,y,(i+.5)/n,(j+.5)/n,nm);
            check(std::isfinite(ray.weight) && ray.weight >= 0, "Invalid optical throughput");
            if (!ray.weight) continue;
            const auto p = intersect(ray,z);
            w.add(ray.weight);
            wx.add(ray.weight*p.x());
            wy.add(ray.weight*p.y());
            xx.add(ray.weight*p.x()*p.x());
            yy.add(ray.weight*p.y()*p.y());
        }
    check(w.value() > 0, "Pupil completely blocked");
    const scalar a = wx.value()/w.value(), b = wy.value()/w.value();
    return {a,b,std::sqrt(std::max(0.,xx.value()/w.value()-a*a)),
                std::sqrt(std::max(0.,yy.value()/w.value()-b*b)),w.value()/(n*n)};
}

TripletLens calibrated(TripletLens::Settings &s, scalar z)
{
    s.exposure = 1;
    s.blades = 0;
    TripletLens lens(s,z/s.mmPerUnit);
    s.exposure = 1/spot(lens,0,0,z).throughput;
    const auto corner = spot(lens,.495*s.sensorWidth,.495*s.sensorWidth*9/16,z);
    check(corner.throughput*s.exposure > .1, "Excessive corner clipping");
    std::cout << s.specialty << " target " << z << " mm, sensor gap " << lens.sensorDistance()
              << " mm, gain " << s.exposure << ", relative corner throughput " << corner.throughput*s.exposure << '\n';
    return {s,z/s.mmPerUnit};
}

// Invert the chief ray map to locate each measured landmark on film.
// Both split targets stay away from the discontinuous diopter edge.
v3s film(const TripletLens &lens, const v3s &p)
{
    auto at = [&](scalar x, scalar y) {
        const auto ray = lens.trace(x,y,0,0);
        check(ray.weight > 0, "Blocked chief ray");
        return intersect(ray,p.z());
    };
    scalar x = -lens.fieldScale()*p.x()/p.z(), y = -lens.fieldScale()*p.y()/p.z();
    constexpr scalar h = .0001;
    for (int i = 0; i < 8; ++i)
    {
        const auto q = at(x,y), delta = p-q;
        if (delta.length() < 1e-7)
        {
            check(std::abs(x) < lens.sensorWidth()*.5 && std::abs(y) < lens.sensorWidth()*9/32,
                  "Landmark outside 16:9 gate");
            return {x,y,0};
        }
        const auto dx = (at(x+h,y)-q)/h, dy = (at(x,y+h)-q)/h;
        const auto det = dx.cross(dy).z();
        check(std::abs(det) > 1e-9, "Degenerate chief ray map");
        x += delta.cross(dy).z()/det;
        y += dx.cross(delta).z()/det;
    }
    throw std::runtime_error("Cannot locate subject");
}

void checkGhosts(TripletLens::Settings s, scalar distance)
{
    // On axis, every ray retraces the normal. For reflections at i and j
    // the ratio to direct is Ri Rj times TWO extra passages through every
    // intervening surface. Check all 45 pairs against this analytic limit.
    constexpr scalar n[] = {1,1.80518,1,1.80518,1,1.62041,1,1.51680,1,1.51680,1};
    // One-way axial optical depths in each gap, computed independently
    // from Schott d-line absorption (per mm) and the prescription thickness.
    constexpr scalar sf = .000824405223, sk = .000248761273, bk = .000208525191;
    constexpr scalar depth[] = {sf*3.251464218,0,sf*.782860039,0,sk*4.509513232,
                                0,bk*11.793747666,0,bk*2.5};
    auto reflect = [](scalar a, scalar b) {
        const auto r = (a-b)/(a+b);
        return r*r;
    };
    s.splitOffset = 4; // Keep the axial path entirely in the covered half.
    const TripletLens straight(s,distance);
    const auto direct = straight.trace(0,0,0,0);
    const auto incident = std::acos(-1.)*s.exposure*std::pow(.5*s.stopDiameter/straight.sensorDistance(),2);
    scalar expectedPass = incident;
    for (int i = 0; i < 10; ++i) expectedPass *= 1-reflect(n[i],n[i+1]);
    for (auto gap : depth) expectedPass *= std::exp(-gap);
    check(std::abs(direct.weight/expectedPass-1) < 1e-5, "Axial direct glass transmission");
    s.ghosts = true;
    const TripletLens lens(s,distance);
    const auto pass = lens.trace(0,0,0,0,0,.5);
    check(!pass.ghost && direct.weight > 0 && std::abs(pass.weight*.8/direct.weight-1)<1e-12,
          "Direct and ghost branch normalization");
    scalar total = 0;
    int pair = 0;
    for (int i = 1; i < 10; ++i)
        for (int j = 0; j < i; ++j)
        {
            const auto ray = lens.trace(0,0,0,0,0,.8+.2*(pair++ + .5)/45);
            auto expected = reflect(n[i],n[i+1])*reflect(n[j],n[j+1]);
            for (int k = j; k < i; ++k) expected *= std::exp(-2*depth[k]);
            for (int k = j+1; k < i; ++k)
            {
                const auto t = 1-reflect(n[k],n[k+1]);
                expected *= t*t;
            }
            const auto actual = ray.weight*.2/(45*direct.weight);
            // The d-line catalogue indices above are rounded to five places.
            check(ray.ghost && std::abs(actual/expected-1) < .0002 && ray.direction.z() > .999999,
                  "Double-reflection path failed its normal-incidence limit");
            total += actual;
        }
    check((1+total)*direct.weight <= incident, "Double-reflection branch added energy");
    std::cout << "Covered axial double-reflection energy / direct " << total << '\n';
}

template<class Op> void mustReject(Op invalid)
{
    try { invalid(); }
    catch (const std::invalid_argument &) { return; }
    throw std::runtime_error("Invalid lens input accepted");
}

void scaledAnamorphic()
{
    TripletLens::Settings s;
    s.specialty = "anamorphic";
    s.mmPerUnit = 1000;
    s.sensorWidth = 29;
    s.stopDiameter = 3.5;
    s.rotation = 12;
    s.bladeCurvature = .8;
    s.exposure = 360;
    auto large = s;
    large.anamorphicScale = 5;
    large.sensorWidth *= 5;
    large.stopDiameter *= 5;
    TripletLens a(s,1.4), b(large,7);
    for (const double focus : {7.1411783512948025,15.315566921245248,7.1411783512948025})
    {
        a.refocus(focus/5);
        b.refocus(focus);
        check(std::abs(5*a.frontVertex()-b.frontVertex()) < 1e-9 &&
              std::abs(5*a.sensorDistance()-b.sensorDistance()) < 1e-9, "Scaled focus travel");
        for (double nm : {450.,587.5618,650.})
        {
            // Equal conjugates in focal lengths preserve direction and solid
            // angle. Five times the glass thickness increases absorption.
            auto r = a.trace(5,3,.43,.26,nm), q = b.trace(25,15,.43,.26,nm);
            check(q.weight>0 && q.weight<r.weight && (r.direction-q.direction).length()<1e-10 &&
                  (r.origin*5-q.origin).length()<1e-9, "Scaled glass geometry or absorption");
        }
        const double z = focus*1000;
        const auto corner = spot(b,.5*145,.5*145*1.4*9/16,z);
        check(corner.throughput>.20 && spot(b,0,0,z).throughput>.90, "Dark Court gate");
    }
    mustReject([&]{ large.anamorphicScale = 0; TripletLens bad(large,7); });
    mustReject([&]{ s.anamorphicScale = 2; s.specialty = "probe"; TripletLens bad(s,.25); });
}

void garden(const fs::path &out)
{
    Setup scene("scenes/garden_glass/quartz-triplet.vx");
    const auto camera = scene.node("persp");
    const auto transform = camera->getMatrix("transform");
    const auto eye = transform.origin();
    const auto rabbit = scene.vertex("rabbit",1330);
    const auto tunnel = scene.node("opening_1")->getVector3d("center");
    TripletLens::Settings s;
    s.mmPerUnit = camera->getScalar("lensMmPerUnit");
    s.specialty = "anamorphic";
    s.sensorWidth = 30;
    const Pose wide(eye,transform.transformVector({1,0,1}));
    const auto z = wide.local(rabbit,s.mmPerUnit).z();
    const auto lens = calibrated(s,z);
    const auto dx = spot(lens,.1,0,z), dy = spot(lens,0,.1,z);
    const auto squeeze = std::abs(dx.x/dy.y);
    const auto sharp = spot(lens,0,0,z);
    const auto blur = spot(lens,0,0,wide.local(tunnel,s.mmPerUnit).z());
    const auto rim = spot(lens,s.sensorWidth*.42,0,z);
    const auto red = spot(lens,s.sensorWidth*.25,0,z,650);
    const auto blue = spot(lens,s.sensorWidth*.25,0,z,450);
    std::cout << "Garden horizontal/vertical field scale " << squeeze
              << ", centre RMS at rabbit " << sharp.radius() << " mm, at tiger "
              << blur.rmsX << " x " << blur.rmsY << " mm, 84% field transmission " << rim.throughput
              << ", 450-650 nm lateral separation " << std::abs(blue.x-red.x) << " mm\n";
    check(squeeze > 1.3 && squeeze < 1.5 && sharp.radius() < .05*blur.radius() &&
          blur.rmsY > 1.2*blur.rmsX, "Anamorphic field, focus or defocus shape");
    check(rim.throughput < 1 && std::abs(blue.x-red.x) > 1e-6, "Missing field falloff or dispersion");
    exportScene(scene,out,wide,s,z);

    // Aim halfway between the tiger's foreground opening and the bunny.
    // Derive the supplement power from the paraxial object distances
    // measured at the convex face and the plano rear face, respectively.
    const Pose split(eye,(rabbit-eye).unit()+(tunnel-eye).unit());
    const auto near = split.local(tunnel,s.mmPerUnit), far = split.local(rabbit,s.mmPerUnit);
    s.specialty = "splitDiopter";
    s.splitPower = 1000/(near.z()-27.5) - 1000/(far.z()-25-2.5/1.5168);
    s.splitRotation = std::atan2(-near.y(),-near.x())*180/std::acos(-1.);
    const auto dual = calibrated(s,far.z());
    const auto a = film(dual,near), b = film(dual,far);
    const auto an = spot(dual,a.x(),a.y(),near.z()), af = spot(dual,a.x(),a.y(),far.z());
    const auto bn = spot(dual,b.x(),b.y(),near.z()), bf = spot(dual,b.x(),b.y(),far.z());
    std::cout << "Garden split " << s.splitPower << " D, tunnel at " << near.z()
              << " mm, bunny at " << far.z() << " mm, near / far plane RMS in mm, "
              << "covered " << an.radius() << " / " << af.radius()
              << ", open " << bn.radius() << " / " << bf.radius() << '\n';
    check(an.radius() < .65*af.radius() && bf.radius() < .65*bn.radius(),
          "Split lens did not resolve the two distinct subject planes");
    auto inverted = s;
    inverted.splitRotation += 180;
    const TripletLens reverse(inverted,far.z()/s.mmPerUnit);
    check(spot(reverse,a.x(),a.y(),near.z()).radius() > 3*an.radius() &&
          spot(reverse,b.x(),b.y(),far.z()).radius() > 3*bf.radius(),
          "Turning the split diopter did not move the covered field");
    mustReject([&]{ inverted.splitPower = -1; TripletLens invalid(inverted,far.z()/s.mmPerUnit); });
    mustReject([&]{ dual.trace(0,0,.1,.1,781); });
    checkGhosts(s,far.z()/s.mmPerUnit);
    exportScene(scene,out,split,s,far.z());
}

void court(const fs::path &out)
{
    Setup scene("scenes/brutalist/fallen-quartz.vx");
    // Centroid of the exposed triangular facet, with the other chip just
    // behind it. Both instances are used by the buried-path contact tests.
    const auto a = scene.vertex("stone1869",12), b = scene.vertex("stone1869",13);
    const auto c = scene.vertex("stone1869",14), target = (a+b+c)/3.;
    const auto other = scene.vertex("stone1942",12);
    const auto axis = v3s(.28,-.7,1).unit();
    check((b-a).cross(c-a).unit().dot(axis) < -.5, "Probe points at a back-facing facet");
    TripletLens::Settings s;
    s.specialty = "probe";
    s.sensorWidth = 6;
    s.mmPerUnit = scene.node("persp")->getScalar("lensMmPerUnit");
    s.stopDiameter = 1.4;
    const scalar z = 242;
    const Pose pose(target-axis*(z/s.mmPerUnit),axis);
    const auto chip = pose.local(other,s.mmPerUnit);
    const auto lens = calibrated(s,z);
    mustReject([&]{ TripletLens invalid(s,.15); });
    const auto sharp = spot(lens,0,0,z);
    const auto blur = spot(lens,0,0,chip.z());
    const auto offset = spot(lens,.1,0,z);
    const auto mag = .1/std::abs(offset.x);
    const auto image = film(lens,chip);
    const auto edge = spot(lens,image.x(),image.y(),chip.z());
    const auto working = z-lens.frontVertex();
    auto shifted = lens;
    shifted.refocus(chip.z()/s.mmPerUnit);
    const auto changed = spot(shifted,0,0,chip.z());
    const auto scale = spot(shifted,.1,0,z);
    std::cout << "Fallen Quartz working distance " << working << " mm, scale " << mag
              << "x, axial RMS at first / second depth " << sharp.radius() << " / " << blur.radius()
              << " mm, refocused " << changed.radius() << " mm, film travel "
              << shifted.sensorDistance()-lens.sensorDistance() << " mm, second chip at "
              << image.x() << ", " << image.y() << " mm on film, transmission " << edge.throughput
              << ", fixed-plane field scale change " << 100*(scale.x/offset.x-1) << "%\n";
    check(working > 10 && working < 50 && mag > .1 && mag < 1, "Unexpected probe working distance or scale");
    check(blur.radius() > sharp.radius() && changed.radius() < blur.radius() &&
          std::abs(scale.x/offset.x-1) > 1e-5,
          "Probe does not focus on distinct chip depths");
    exportScene(scene,out,pose,s,z);
}
}

int main(int argc, char **argv)
{
    PathRng::setEnabled(true);
    try
    {
        check(argc == 1 || (argc == 3 && std::string(argv[1]) == "--write-scenes"),
              "Usage: vxr_specialty_test [--write-scenes output_directory]");
        const fs::path out = argc == 3 ? argv[2] : "";
        scaledAnamorphic();
        garden(out);
        court(out);
        return 0;
    }
    catch (const std::exception &e)
    {
        std::cerr << "Specialty lens test failed: " << e.what() << '\n';
        return 1;
    }
}
