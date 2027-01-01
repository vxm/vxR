// Standalone numerical checks. No HDRI, pixel sampler or application entry point.
#include "graded_ray_test.h"
#include "air_visibility_test.h"
#include "air_lens_test.h"
#include <iomanip>
#include <limits>

using namespace vxCore;
namespace
{
void check(bool ok, const char *why)
{
    if (!ok) throw std::runtime_error(why);
}
template<class F> void invalid(F f)
{
    try { f(); } catch (const std::invalid_argument &) { return; }
    throw std::runtime_error("Invalid heated-air configuration accepted");
}

void physicalChecks()
{
    // Dry air at 450 ppm CO2. Ciddor (1996), Table 1, Eq. (5).
    const HeatedAir standard({20,20,100000});
    check(std::abs(1e8*(standard.ambient(633)-1)-26824.4) < .05, "Ciddor dry-air reference");
    const HeatedAir hot({});
    const auto surface = hot.sample({},550);
    check(surface.n < hot.ambient(550) && surface.gradient.y() > 0 &&
          hot.ambient(450) > hot.ambient(650) && hot.ambient(0) == hot.ambient(550),
          "Wrong sign of thermal refraction or dispersion");
    check(standard.sample({},550).gradient.length() == 0 &&
          hot.sample(hot.upper(),550).n == hot.ambient(550), "Air support changed");
    invalid([] { HeatedAir bad({40,35}); });
    invalid([] { HeatedAir bad({20,40,0}); });
    invalid([] { HeatedAir bad({20,40,100000,0}); });
    std::cout << "Ciddor 550 nm: surface " << surface.n << ", ambient " << hot.ambient(550) << '\n';
}

struct Court final : Scene
{
    explicit Court(std::string path = std::string(VXR_SOURCE_DIR)+"/scenes/brutalist/heat.vx")
        : Scene(std::make_shared<ImageProperties>(3840,2160),"bvh")
    {
        GeoGrid::setBackend(MeshBackend::kBvh);
        FileUtils::path = FileUtils::removeLastFileOnRoute(path);
        m_nodeDB = std::make_shared<SceneParser>(path);
        check(m_nodeDB->procesScene() == VS::kSuccess,"Sun Court parse");
        buildDefaultShader();
        buildShaders();
        buildCameras();
        buildGeometries(1);
        m_accel->updateCache();
        buildHeatedAir();
        check(heatedAir() && camera()->spectralTransport() && camera()->hasTriplet(),"Missing optical setup");
    }

    // Compare the same transmitted bundle in both media. These are
    // displacements on the sculpture in world space, not image shifts.
    void crest() const
    {
        const auto subject = m_nodeDB->getNodeByName("venus");
        check(subject && subject->type() == "vxGeometry" && subject->node(),"Missing Venus mesh");
        const auto venus = std::static_pointer_cast<TriangleMesh>(subject->node());
        const auto settings = sunCourtLensSettings(*m_nodeDB,FileUtils::path);
        const TripletLens lens(settings,camera()->focusDistance());
        const auto placement = camera()->transform();
        // Same camera-space basis as Camera::ray for spherical lenses.
        const auto orient = [](const v3s &p) {
            const scalar k = std::sqrt(.5);
            return v3s((p.z()+p.x())*k,p.y(),(p.z()-p.x())*k);
        };
        constexpr unsigned nm = 550, samples = 48;
        SpectralPath::Scope band(SpectralPath::at(nm));
        unsigned transmitted = 0;
        scalar minShift = std::numeric_limits<scalar>::infinity(), maxShift = 0;
        scalar minBend = minShift, maxBend = 0;
        for (unsigned i = 0; i < samples; ++i)
        {
            const auto u = std::fmod((i+.5)*.61803398874989485,1.);
            const auto sample = lens.trace(0,0,u,(i+.5)/samples,nm);
            check(sample.weight >= 0 && std::isfinite(sample.weight),"Invalid pupil weight");
            if (!sample.weight) continue;
            ++transmitted;
            const Ray ray(placement.transformPoint(orient(sample.origin)/lens.mmPerUnit()),
                          placement.transformVector(orient(sample.direction)),VisionType::kAll);
            Collision straight, curved;
            const auto end = traceAir(ray,curved);
            check(throwStraight(ray,straight) && straight.m_geo == venus.get() &&
                  curved.isValid() && curved.m_geo == venus.get(),"Crest sightline lost Venus");
            const auto shift = straight.position().distance(curved.position())*1000;
            const auto bend = 1000*std::atan2(ray.direction().cross(end.tangent).length(),
                                             ray.direction().dot(end.tangent));
            check(std::isfinite(shift) && std::isfinite(bend),"Nonfinite crest measurement");
            minShift = std::min(minShift,shift);
            maxShift = std::max(maxShift,shift);
            minBend = std::min(minBend,bend);
            maxBend = std::max(maxBend,bend);
        }
        check(transmitted && minShift > 0 && minBend > 0,"No refracted sightline over the crest");
        std::cout << "Crest at " << nm << " nm, sensor centre, " << transmitted << "/" << samples
                  << " transmitted and hit Venus in both media, 3D hit shift " << minShift
                  << " to " << maxShift << " mm, deflection " << minBend << " to " << maxBend << " mrad\n";

        // Track one point independently of the aperture average and path noise.
        // Keep the rear-plane sample at the origin while moving the film point.
        auto fixed = settings;
        fixed.fullPupil = true;
        const TripletLens reference(fixed,camera()->focusDistance());
        const scalar pitch = fixed.sensorWidth/3840;
        const auto point = [&](scalar column, scalar row, bool warm) {
            const auto s = reference.trace(-pitch*column,-pitch*row,0,0,nm);
            check(s.weight > 0,"Central pupil sample was blocked");
            const Ray ray(placement.transformPoint(orient(s.origin)/reference.mmPerUnit()),
                          placement.transformVector(orient(s.direction)),VisionType::kAll);
            Collision hit;
            if (warm) traceAir(ray,hit);
            else throwStraight(ray,hit);
            check(hit.isValid() && hit.m_geo == venus.get(),"Lost reference point on Venus");
            return hit.position();
        };
        // Solve in pixels for a heated ray that hits the same 3D point.
        const auto target = point(0,0,false);
        scalar x = 0, y = 0;
        constexpr scalar h = .001;
        for (unsigned i = 0; i < 6; ++i)
        {
            const auto residual = target-point(x,y,true);
            if (residual.length() < 1e-9) break;
            const auto dx = (point(x+h,y,true)-point(x-h,y,true))/(2*h);
            const auto dy = (point(x,y+h,true)-point(x,y-h,true))/(2*h);
            const auto a = dx.dot(dx), b = dx.dot(dy), c = dy.dot(dy), det = a*c-b*b;
            check(det > 1e-10*a*c,"Degenerate projection on Venus");
            x += (c*dx.dot(residual)-b*dy.dot(residual))/det;
            y += (a*dy.dot(residual)-b*dx.dot(residual))/det;
        }
        const auto error = target.distance(point(x,y,true));
        const auto shiftPixels = std::hypot(x,y);
        check(error < 1e-8 && std::abs(shiftPixels-.694) < .01,"Unexpected crest reprojection");
        std::cout << "Fixed rear pupil at UHD: shift " << shiftPixels
                  << " px, 3D residual " << error << " m\n";
    }

    void configuration()
    {
        const auto node = m_nodeDB->getNodeByName("heatedSandAir");
        const auto original = node->attributes();
        for (const char *bad : {"terrain = \"venus\"", "terrain = \"missing\"",
                                "ambientC = 80", "scaleHeight = 0", "pressurePa = \"dry\""})
        {
            auto attrs = std::vector<Attribute>{m_nodeDB->parseAttribute(bad)};
            if (attrs[0].first != "terrain")
                attrs.push_back(m_nodeDB->parseAttribute("terrain = \"sand drifts\""));
            node->setAttributes(attrs);
            invalid([&] { buildHeatedAir(); });
        }
        node->setAttributes({m_nodeDB->parseAttribute("terrain = \"sand\""),
                             m_nodeDB->parseAttribute("surfaceC = 28")});
        buildHeatedAir();
        check(!heatedAir(),"Isothermal control did not select straight traversal");
        node->setAttributes(original);
        m_volumes.emplace_back(v3s::zero,v3s(1,1,1),v3s(.1,.1,.1));
        invalid([&] { buildHeatedAir(); });
        m_volumes.clear();
        m_lights.emplace_back();
        invalid([&] { buildHeatedAir(); });
        m_lights.clear();
        buildHeatedAir();
    }

    void paths() const
    {
        const auto &air = *heatedAir();
        const auto nm = 550u;
        SpectralPath::Scope band(SpectralPath::at(nm));
        check(std::abs(air.terrainStep()-.03125) < 1e-10,"Incorrect terrain pitch");
        const auto initial = camera()->lookRay();
        Collision a, b;
        check(throwStraight(initial,a) && throwRay(initial,b) && a.m_geo == b.m_geo,
              "Camera centre lost the subject");
        const auto center = a.position().distance(b.position());
        unsigned hits = 0, escapes = 0;
        scalar bend = 0, shift = 0, difference = 0, derivativeError = 0;
        // Surface-relative probes inside and beyond the fallen drift. Include
        // both sides of the room and both edge ramps of the thermal domain.
        for (const scalar x : {-14.5,-6.,-2.,0.,2.,4.,6.,14.5})
        for (const scalar z : {-6.,-3.,0.,3.,6.,12.})
        {
            const auto base = air.sample({x,0,z},nm);
            const v3s origin(x,.018-base.height,z);
            const auto field = air.sample(origin,nm);
            check(field.n < air.ambient(nm) && field.gradient.y() > 0 &&
                  field.gradient.length() <= air.curvatureBound(nm),"Hot layer missed terrain");
            for (unsigned i = 0; i < 3; ++i)
            {
                v3s offset;
                offset[i] = 1e-6;
                const auto estimate = (air.sample(origin+offset,nm).n-air.sample(origin-offset,nm).n)/2e-6;
                derivativeError = std::max(derivativeError,std::abs(field.gradient[i]-estimate));
            }
            const Ray ray(origin,{.3,-.012,1});
            const auto path = traceAir(ray,a,2);
            const auto fine = traceAir(ray,b,2,1e-9);
            check(a.isValid() == b.isValid() && a.m_geo == b.m_geo && a.m_primitiveId == b.m_primitiveId,
                  "Refining the curved visibility changed the nearest surface");
            if (a.isValid()) ++hits; else ++escapes;
            check(path.optical > path.length && path.optical <= air.ambient(nm)*path.length+1e-12,
                  "Wrong optical length for the warm layer");
            difference = std::max(difference,path.position.distance(fine.position));
            bend = std::max(bend,path.tangent.distance(ray.direction()));
            shift = std::max(shift,path.position.distance(origin+ray.direction()*path.length));
        }
        std::cout << "Sun Court: centre shift " << center << " m, " << hits << " hits, " << escapes
                  << " clear to 2 m, max bend " << bend << " rad, max displacement " << shift
                  << " m, max refinement change " << difference << " m, gradient error "
                  << derivativeError << " /m\n";
        check(hits && escapes && bend > 1e-5 && shift > 1e-5,"No measurable effect at grazing angles");
        check(derivativeError < 1e-9 && difference < 1e-7,"Sun Court gradient or path did not converge");
    }
};
}

int main(int argc, char **argv)
{
    try
    {
        std::cout << std::setprecision(14);
        if (argc == 3 && std::string(argv[1]) == "--crest")
        {
            Court(argv[2]).crest();
            return 0;
        }
        check(argc == 1,"Usage: vxr_heat_test [--crest scene.vx]");
        gradedRayTest();
        physicalChecks();
        airVisibilityTest();
        airLensTest();
        Court scene;
        scene.configuration();
        scene.paths();
        std::cout << "Heated-air numerical checks passed\n";
    }
    catch (const std::exception &e)
    {
        std::cerr << "Heated-air test failed: " << e.what() << '\n';
        return 1;
    }
}
