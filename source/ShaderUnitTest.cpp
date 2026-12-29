#include "ShaderUnitTest.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <iostream>
#include <sstream>

#include "Camera.h"
#include "Colorimetry.h"
#include "CausticCone.h"
#include "SphereManifold.h"
#include "Collision.h"
#include "Color.h"
#include "CompensatedSum.h"
#include "Conductor.h"
#include "ContactBuffer.h"
#include "Cylinder.h"
#include "Denoise.h"
#include "AdaptiveSampling.h"
#include "Ggx.h"
#include "Light.h"
#include "LightPaths.h"
#include "MathUtils.h"
#include "Matrix44.h"
#include "Plane.h"
#include "Ray.h"
#include "RenderProcess.h"
#include "Scene.h"
#include "SceneParser.h"
#include "FractureCloud.h"
#include "FractureImporter.h"
#include "Sphere.h"
#include "Subsurface.h"
#include "TriangleMesh.h"
#include "MeshInstance.h"

#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#ifndef VXR_SOURCE_DIR
#define VXR_SOURCE_DIR "."
#endif

using namespace vxCore;

namespace
{

int g_fails = 0;

void fail(const char *msg)
{
	std::cout << "  FAIL " << msg << std::endl;
	g_fails++;
}

bool near(scalar a, scalar b)
{
	return std::abs(a - b) < scalar(1e-5);
}

Collision hitAt(const v3s &pos, const v3s &n)
{
	Collision col;
	col.setPosition(pos);
	col.setNormal(n);
	col.setValid(true);
	return col;
}

void testRadiancePrecision()
{
	// The next representable double after 1.0 rounds to 1.0 in binary32.
	const scalar fine = std::nextafter(1.0, 2.0);
	SceneParser parser("");
	Node light;
	light.addAttribute(parser.parseAttribute("intensity = 1.0000000000000002"));
	light.addAttribute(parser.parseAttribute("color = 256 1.0000000000000002 1e-60"));
	light.addAttribute(parser.parseAttribute("gain = 3"));
	const Color tint = light.getColor("color");
	if (light.getScalar("intensity") != fine || light.getScalar("gain") != 3 ||
		tint.r() != 1 || tint.g() != fine / 256 || tint.b() != 1e-60 / 256)
		fail("scene input lost binary64 light or color precision");

	const auto signedRgb = (Color(-3, -5, 9, 1) + Color(1.0)) / Color(2, 4, 5, 2);
	if (signedRgb.r() != -1 || signedRgb.g() != -1 || signedRgb.b() != 2)
		fail("linear RGB addition or channel division changed sign or operand order");

	// Three additions of 1 are each too small to change 2^54 on their own.
	constexpr scalar bright = 0x1p54;
	RadianceSum sum;
	sum.add(Color(bright, 0, bright, 1));
	for (int i = 0; i < 3; ++i)
		sum.add(Color(1, fine, 1, 1));
	sum.add(Color(0, 0, -bright, 1));
	const auto result = sum.value();
	if (result.r() != bright + 4 || result.g() != 3 * fine || result.b() != 3)
		fail("radiance summation discarded low-order light contributions");

	ContactBuffer buffer(2);
	buffer.pixel(0) = Color(fine, 1e-60, 1e60, 1);
	buffer.pixel(1) = Color(-0.25, bright, 0, 1);
	std::ostringstream out;
	if (!buffer.writeNpy(out, 2, 1))
	{
		fail("could not write RGB64 master");
		return;
	}
	const auto file = out.str();
	const scalar rgb[] = {fine, 1e-60, 1e60, -0.25, bright, 0};
	if (file.size() < 10 || file.compare(0, 8, "\x93NUMPY\x01\x00", 8) != 0)
	{
		fail("invalid NPY prefix");
		return;
	}
	const size_t offset = 10 + static_cast<unsigned char>(file[8]) +
						  256 * static_cast<unsigned char>(file[9]);
	if (file.size() != offset + sizeof(rgb) || file[offset - 1] != '\n' ||
		file.find("f8") >= offset || file.find("(1, 2, 3)") >= offset ||
		std::memcmp(file.data() + offset, rgb, sizeof(rgb)) != 0)
		fail("RGB64 master changed channel values, order or array shape");
}

void testAdaptiveBudget()
{
	AdaptivePilot flat, noisy, moderate;
	for (unsigned i = 0; i < AdaptivePilot::trials; ++i)
	{
		flat.add(Color(3, 2, 1, 1));
		noisy.add(Color(0, 0, i == 0 ? 100 : 0, 1));
		moderate.add(Color(i % 2 ? 0.5 : 1.5, 0, 0, 1));
	}
	if (flat.budget(192, 0.05) != 80 || noisy.budget(192, 0.05) != 192 ||
		moderate.budget(192, 0.05) != 108 || moderate.budget(192, 0.1) != 80)
		fail("adaptive trial variance, color channel, cap or sample floor");
	if (flat.highlightRisk() || !noisy.highlightRisk() || noisy.budget(192, 1) != 192)
		fail("rare blue highlight must trigger full sampling even at loose tolerance");
	flat.markSpecularRisk();
	if (flat.budget(192, 0.1) != 192)
		fail("unobserved glint on a specular surface");
	for (unsigned budget : {80u, 108u, 192u})
	{
		const scalar weight = AdaptivePilot::freshWeight(192, budget);
		if (std::abs(AdaptivePilot::trials + weight * (budget - AdaptivePilot::trials) - 192) > 1e-12)
			fail("adaptive weights must preserve constant radiance");
	}
	// Enumerate all pilot outcomes for a rare emitter. The conditional mean
	// of the independent continuation is known exactly for each budget.
	scalar probability = std::pow(127.0 / 128, AdaptivePilot::trials), expected = 0;
	for (unsigned hits = 0; hits <= AdaptivePilot::trials; ++hits)
	{
		AdaptivePilot pilot;
		for (unsigned i = 0; i < AdaptivePilot::trials; ++i)
		{
			pilot.add(Color(i < hits ? 128 : 0, 0, 0, 1));
		}
		const auto budget = pilot.budget(192, 0.085);
		const scalar fresh = AdaptivePilot::freshWeight(192, budget) * (budget - AdaptivePilot::trials);
		expected += probability * (128 * hits + fresh) / 192;
		probability *= scalar(AdaptivePilot::trials - hits) / ((hits + 1) * 127);
	}
	if (std::abs(expected - 1) > 1e-12)
		fail("rare-event adaptive estimator changed mean energy");
}

void testSphereManifold()
{
	// Independently trace a unit sphere with vector Snell refraction.
	auto outgoing = [](scalar k, const v3s &dir) {
		auto bend = [](const v3s &d, const v3s &n, scalar ratio) {
			const auto tangent = (d - n*d.dot(n))*ratio;
			return tangent - n*std::sqrt(1 - tangent.dot(tangent));
		};
		const scalar z = k*dir.z();
		const auto entry = dir*(z - std::sqrt(1 - k*k + z*z)) - v3s::constZ*k;
		const auto inside = bend(dir, entry, 1./1.5);
		const auto exit = entry - inside*(2*inside.dot(entry));
		return bend(inside, exit.inverted(), 1.5);
	};
	const scalar area = 5.8e-5;
	for (scalar k : {1.2, 2.0})
	{
		const int count = k < 1.5 ? 3 : 1;
		const scalar angle = .04;
		const v3s light(std::sin(angle), 0, std::cos(angle));
		SphereManifold proposal;
		if (!proposal.prepare(v3s::constZ, k, light, area))
			fail("reachable sun rejected");
		v3s directions[3];
		for (int j = 0; j < count; ++j)
		{
			auto &dir = directions[j];
			if (!proposal.solve(light, (j+.5)/count, dir) ||
				(outgoing(k, dir) - light).length() > 1e-11)
			{
				fail("manifold path missed sampled light");
				return;
			}
			for (int h = 0; h < j; ++h)
				if ((dir - directions[h]).length() < 1e-6)
					fail("repeated manifold root");
			// Solid angle change from the two orthogonal directional derivatives.
			auto differential = [&](const v3s &t) {
				const auto delta = t*1e-6;
				return (outgoing(k, (dir+delta).unit()) - outgoing(k, (dir-delta).unit()))*5e5;
			};
			const auto jac = differential(v3s::constY).cross(differential(dir.cross(v3s::constY))).length();
			if (std::abs(proposal.pdf(dir)*area*count - jac) > 1e-7)
				fail("incorrect manifold density or root probability");
		}
		if (proposal.prepare(v3s::constZ, k, v3s::constZ.inverted(), area) ||
			proposal.pdf(directions[0]) != 0)
			fail("unreachable sun retained proposal density");
	}
}

void testCausticCone()
{
	CausticCone cone;
	const auto n = v3s::constZ;
	if (cone.consider(n, 2, n) || cone.consider(n * -3, 1, n) ||
		cone.consider(n * 9, 1, n) || !cone.consider(n * 2, 1, n) ||
		cone.consider(n * 3, 1, n) || cone.pdf(v3s::constY) != 0)
		fail("glass cone visibility or selection");

	// Constant radiance through a coaxial sphere covers sin^2(theta)
	// of a cosine hemisphere. Integrate both balance-weighted proposals.
	scalar energy = 0;
	constexpr int count = 16384;
	for (int i = 0; i < count; ++i)
	{
		const scalar u = (i + .5) / count;
		const auto dir = cone.sample(u, u * 31);
		const scalar q = cone.pdf(dir);
		const scalar p = n.dot(dir) / MathUtils::PI;
		if (!(q > 0) || std::abs(dir.length() - 1) > 1e-12)
		{
			fail("glass cone sampled outside support");
			return;
		}
		energy += p / (p + q);
		const v3s cosineDir(std::sqrt(u), 0, std::sqrt(1 - u));
		const scalar other = cone.pdf(cosineDir);
		const scalar cosinePdf = cosineDir.z() / MathUtils::PI;
		if (other > 0)
			energy += cosinePdf / (cosinePdf + other);
	}
	if (std::abs(energy / count - .25) > 1e-8)
		fail("glass cone balance weights changed irradiance");
}

void testRenderWorkers(unsigned width, unsigned height, bool adaptive = false, bool stable = false)
{
	// With no geometry or lighting map, every primary ray visits the visible
	// dome exactly once. A repeated pixel can have the right RGB but extra rays.
	struct Sky : Image
	{
		mutable std::atomic<unsigned> visits{0};
		Sky() : Image("") {}
		Color compute(const Collision &hit) const override
		{
			visits.fetch_add(1, std::memory_order_relaxed);
			return Color(1 + hit.u(), 1 + hit.v(), 1, 1);
		}
	};
	struct TestScene : Scene
	{
		TestScene(const ImagePropertiesHandle &props, const ImageHandle &sky) : Scene(props)
		{
			setCamera(std::make_shared<Camera>(props));
			m_domes.push_back(std::make_shared<Dome>(sky));
		}
	};

	auto props = std::make_shared<ImageProperties>(width, height);
	auto sky = std::make_shared<Sky>();
	TestScene scene(props, sky);
	vxCompute::RenderProcess renderer(props, 8);
	renderer.setScene(&scene);
	renderer.setSeed(6191);
	renderer.setStableSamples(stable);
	if (adaptive)
	{
		renderer.setSamples(96);
		renderer.setAdaptiveTolerance(0.1);
	}
	std::string reference;
	for (unsigned workers : {1u, 6u, 3u})
	{
		sky->visits = 0;
		renderer.setNMaxThreads(workers);
		renderer.setDenoise(workers > 1);
		std::ostringstream out;
		if (renderer.execute() != Status::code::kSuccess || !renderer.writeLinearNpy(out))
		{
			fail("worker test could not render the linear master");
			return;
		}
		if (sky->visits != renderer.primarySamples() || renderer.progress() != 100 ||
			(!adaptive && sky->visits != width * height * renderer.samples()) ||
			(adaptive && (sky->visits < width * height * 80 || sky->visits >= width * height * 96)))
			fail("workers skipped or duplicated samples or miscounted progress");
		if (workers == 1)
			reference = out.str();
		else if (out.str() != reference)
			fail("worker count changed a seeded binary64 render");
	}
}

void testFogTransport()
{
	struct Background : Image
	{
		Background() : Image("") {}
		Color compute(const Collision &) const override { return Color(1); }
	};
	struct MistScene : Scene
	{
		MistScene(const ImagePropertiesHandle &props) : Scene(props)
		{
			setCamera(std::make_shared<Camera>(props));
			auto white = std::make_shared<Background>();
			m_domes.push_back(std::make_shared<Dome>(white));
			m_domes.front()->setLightImage(white);
			m_volumes.emplace_back(v3s(-100,-100,-100), v3s(100,100,100), v3s::zero);
			m_volumes.back().setGrid({2,2,2}, {1,1,1,1,1,1,1,1});
			m_volumes.back().setScattering({.003,.003,.003}, .55);
		}
	};
	auto props = std::make_shared<ImageProperties>(10, 4);
	MistScene scene(props);
	const Ray ray(v3s::zero, v3s::constX);
	const auto direct = scene.attenuate(Color(1), ray);
	const auto combined = scene.propagate(Color(1), ray);
	// Uniform lighting with positive attenuation along every light ray.
	if (!near(direct.r(), std::exp(-.3)) || !(combined.r() > direct.r() && combined.r() < 1))
		fail("fog source must include light-side attenuation");

	vxCompute::RenderProcess renderer(props, 8);
	renderer.setScene(&scene);
	renderer.setSeed(8941);
	renderer.setMis(false);
	renderer.setDenoise(false);
	std::string serial;
	for (unsigned workers : {1u, 4u})
	{
		renderer.setNMaxThreads(workers);
		std::ostringstream out;
		if (renderer.execute() != Status::code::kSuccess || !renderer.writeLinearNpy(out))
			fail("fog worker render failed");
		if (workers == 1)
			serial = out.str();
		else if (out.str() != serial)
			fail("worker count changed single scattering");
	}
}

void testMedium()
{
	MU::seedRand(1249, 6);
	constexpr int trials = 80000;
	// HG has Legendre moments g^l. Test both the mean and l=2, including
	// directions near the poles where a poorly conditioned frame can fail.
	for (scalar g : {-0.92, -0.45, 0.0, 1e-10, 0.57, 0.98})
	{
		scalar first = 0, second = 0;
		v3s sum = v3s::zero;
		const auto in = g < 0 ? v3s::constZ : v3s(1, -2, 3).unit();
		for (int i = 0; i < trials; ++i)
		{
			const auto out = Subsurface::scatter(in, g);
			if (!(std::abs(out.length() - 1) < 1e-12))
			{
				fail("invalid phase direction");
				return;
			}
			const scalar mu = in.dot(out);
			first += mu;
			second += (3 * mu * mu - 1) / 2;
			sum = sum + out;
		}
		if (std::abs(first / trials - g) > 0.01 ||
			std::abs(second / trials - g * g) > 0.01 ||
			(sum / trials - in * g).length() > 0.012)
			fail("Henyey-Greenstein moments or azimuth");
	}

	// Compare delta tracking to independent integration of optical depth
	// on a fixed chord. Rejected events must not advance the caller's point.
	Sphere sphere;
	GgxMaterial medium;
	medium.subsurfaceMeanFreePath = 0.65;
	medium.subsurfaceDensityVariation = 0.9;
	medium.subsurfaceScale = 0.47;
	medium.subsurfaceSeed = 37;
	GgxMaterial veined = medium;
	veined.subsurfaceVeinWidth = 0.24;
	veined.subsurfaceVeinColor = Color(.98,.73,.8,1);
	const Color host(.68,.86,.93,1);
	if (!near(Subsurface::veinAlbedo(veined,host,0).r(), .68) ||
		!near(Subsurface::veinAlbedo(veined,host,-1).r(), .98) ||
		!near(Subsurface::veinAlbedo(veined,host,-.5).r(), .83) ||
		!near(Subsurface::veinAlbedo(medium,host,-1).r(), .68))
		fail("Volume vein colour did not interpolate between host and inclusion");
	GgxMaterial stretched = veined;
	stretched.subsurfaceVeinStretch = 4;
	bool seam = false, base = false;
	for (int i = 0; i < 512; ++i)
	{
		const v3s sample(i * 0.023, 0.2, 0.1);
		const scalar f = veined.mediumField(sample);
		if (stretched.mediumField(v3s(sample.x(), 4 * sample.y(), sample.z())) != f)
			fail("subsurface vein stretch must preserve transverse spacing");
		if (!(f >= -1 && f <= 0) ||
			(std::abs(medium.mediumField(sample)) >= 0.24 && f != 0))
			fail("subsurface vein bounds or host density");
		seam |= f < -0.9;
		base |= f == 0;
	}
	if (!seam || !base)
		fail("missing subsurface seam or host material");
	const v3s start(-0.3, 0.2, 0.1);
	const auto dir = v3s(1, -0.25, 0.1).unit();
	constexpr scalar distance = 0.68;
	scalar depth = 0;
	int transmitted = 0;
	for (int i = 0; i < trials; ++i)
	{
		const auto sample = start + dir * (distance * (i + 0.5) / trials);
		const scalar field = medium.mediumField(sphere.materialPosition(sample));
		depth += (1 + medium.subsurfaceDensityVariation * field) * distance /
				 (trials * medium.subsurfaceMeanFreePath);
		v3s point = start;
		scalar local;
		if (!Subsurface::collision(sphere, medium, point, dir, distance, local))
		{
			++transmitted;
			if (point != start)
				fail("null events moved the ray origin");
		}
		else if (!(point.distance(start) < distance && std::abs(local) <= 1 &&
				   local == medium.mediumField(sphere.materialPosition(point))))
			fail("invalid medium collision");
	}
	if (std::abs(scalar(transmitted) / trials - std::exp(-depth)) > 0.008)
		fail("heterogeneous optical depth");
}

void testRoughBoundary()
{
	scalar ct;
	if (!near(GgxBrdf::dielectricFresnel(1, 1.5, ct), 0.04) || !near(ct, 1) ||
		GgxBrdf::dielectricFresnel(0.5, 1.5, ct) != 1 || ct != 0)
		fail("dielectric Fresnel or total internal reflection");
	const scalar F = GgxBrdf::dielectricFresnel(0.6, 1 / 1.5, ct);
	const scalar reverse = GgxBrdf::dielectricFresnel(ct, 1.5, ct);
	if (!near(F, reverse) || !near(ct, 0.6))
		fail("Snell and Fresnel reversal");

	MU::seedRand(9234, 21);
	GgxMaterial m;
	m.roughBoundary = true;
	m.subsurfaceMeanFreePath = 0.02;
	m.ior = 1;
	const auto n = v3s::constY;
	const v3s v(0.6, 0.8, 0);
	GgxBrdf matched(m, Color(1), n, v);
	if (matched.enter().direction != v.inverted() || matched.sampleExit().direction != v)
		fail("matched dielectric must be transparent");
	m.ior = 1.5;
	m.roughness = 0.55;
	m.anisotropy = 0.52;
	m.anisotropyRotation = 34;
	GgxBrdf b(m, Color(1), n, v);
	b.setExit();
	scalar integral = 0, flux = 0, transmitted = 0, sampled = 0;
	constexpr int count = 400;
	for (int i = 0; i < count; ++i)
	{
		const scalar y = (i + 0.5) / count, r = std::sqrt(1 - y * y);
		for (int j = 0; j < count; ++j)
		{
			const scalar phi = 2 * MU::PI * (j + 0.5) / count;
			const auto e = b.evaluate({r * std::cos(phi), y, r * std::sin(phi)});
			integral += e.pdf;
			flux += e.projected.r();
			const auto event = b.sampleExit();
			if (event.weight == 0)
				continue;
			if (event.reflected)
			{
				if (event.direction.dot(n) >= 0)
					fail("internal reflection escaped");
				continue;
			}
			const auto check = b.evaluate(event.direction);
			if (!(check.pdf > 0 && std::abs(check.projected.r() / check.pdf - event.weight) < 1e-9))
			{
				fail("refracted sample has inconsistent density or masking");
				return;
			}
			++transmitted;
			sampled += event.weight;
		}
	}
	if (std::abs(transmitted - integral * 2 * MU::PI) > 0.007 * count * count ||
		std::abs(sampled - flux * 2 * MU::PI) > 0.007 * count * count || !(flux > 0))
		fail("rough BTDF density or flux disagrees with quadrature");
	const auto guide = Subsurface::guide(m, Color(0, 0.5, 1, 1), v3s::zero);
	if (!(guide.r() == 0 && guide.g() > 0 && guide.g() < 0.5 && guide.b() == 1))
		fail("subsurface denoising guide range");
}

void testSubsurface()
{
	const auto n = v3s::constY;
	MU::seedRand(1729, 11);
	Sphere sphere;
	sphere.setRadius(1);
	sphere.updateBoundingBox();
	// For pure absorption and unit mean free path a chord of length
	// 2 mu survives with probability exp(-2 mu), sampled with pdf 2 mu.
	constexpr int trials = 50000;
	int escaped = 0;
	Collision exit;
	Color weight;
	GgxMaterial medium;
	medium.subsurfaceMeanFreePath = 1;
	const auto diffuse = GgxBrdf::diffuseExit(n, 1.44);
	scalar flux = 0;
	for (int i = 0; i < trials; ++i)
	{
		if (Subsurface::walk(sphere, n, n, medium, Color(0), 1, exit, weight))
			++escaped;
		const scalar mu = (i + 0.5) / trials;
		flux += diffuse.evaluate({std::sqrt(1 - mu*mu), mu, 0}).projected.r();
	}
	if (std::abs(scalar(escaped) / trials - (1 - 3 * std::exp(-2.0)) / 2) > 0.008 ||
		std::abs(2 * MU::PI * flux / trials - 1) > 1e-8)
		fail("subsurface Beer-Lambert chord survival or exit normalization");

	TriangleMesh mesh;
	mesh.open();
	for (auto p : {v3s::zero, v3s::constX, v3s::constY, v3s::constZ})
		mesh.addVertexTransformed(p);
	mesh.addTriangle(0, 2, 1).computeArea();
	mesh.addTriangle(0, 1, 3).computeArea();
	mesh.addTriangle(0, 3, 2).computeArea();
	mesh.addTriangle(1, 2, 3).computeArea();
	mesh.close();
	medium.subsurfaceMeanFreePath = 1e6;
	const v3s start(0.25, 0.25, 0);
	for (int i = 0; i < 256; ++i)
	{
		if (!Subsurface::walk(mesh, start, v3s::constMinusZ, medium, Color(1), 1, exit, weight) ||
			exit.position().z() <= 0 || weight.r() != 1)
		{
			fail("subsurface walk through a closed tetrahedron");
			break;
		}
	}
}

void testGgx()
{
	const v3s n = v3s::constY;
	const Color base(0.8, 0.3, 0.1, 1);
	const GgxBrdf glass({0.5, 0, 1.5}, Color(0.0), n, n);
	const GgxBrdf metal({0.5, 1, 1.5}, base, n, n);
	const auto spec = glass.evaluate(n);
	const auto copper = metal.evaluate(n);
	// alpha = 0.25, D(N) / 4 = 4/pi. Dielectric F0 is 4%, independent
	// of the base pigment. A conductor has no diffuse term.
	if (!near(spec.projected.r(), 0.04 * 4 / MU::PI) ||
		!near(copper.projected.r(), 0.8 * 4 / MU::PI) ||
		!near(copper.projected.b(), 0.1 * 4 / MU::PI) ||
		!near(copper.pdf, 4 / MU::PI))
		fail("GGX normal incidence reflectance or PDF");

	GgxMaterial clay;
	clay.ior = 1;
	clay.diffuseSigma = .58;
	const scalar variance = clay.diffuseSigma * clay.diffuseSigma;
	const scalar A = 1 - .5*variance/(variance+.33);
	const scalar B = .45*variance/(variance+.09);
	const v3s eye(.8,.6,0), illumination(.6,.8,0);
	const auto rough = GgxBrdf(clay, base, n, eye).evaluate(illumination);
	const auto clayReverse = GgxBrdf(clay, base, n, illumination).evaluate(eye);
	if (!near(rough.projected.r(), .8*.8*(A+B*.6)/MU::PI) ||
		!near(rough.projected.r()/.8, clayReverse.projected.r()/.6) ||
		!near(rough.pdf, .8/MU::PI))
		fail("Oren-Nayar response, reciprocity or PDF");
	clay.diffuseSigma = 0;
	if (!near(GgxBrdf(clay, base, n, eye).evaluate(illumination).projected.r(), .8*.8/MU::PI))
		fail("zero diffuse sigma must recover Lambert");
	const GgxBrdf smooth({0.15, 1, 1.5}, base, n, n);
	const auto side = v3s(0.6, 0.8, 0);
	if (!(smooth.evaluate(n).projected.r() > copper.projected.r() &&
		  smooth.evaluate(side).projected.r() < metal.evaluate(side).projected.r()))
		fail("lower GGX roughness did not narrow the highlight");

	const GgxBrdf matched({0.5, 0, 1}, base, n, n);
	if (!near(matched.evaluate(n).projected.r(), base.r() / MU::PI) ||
		metal.evaluate(n.inverted()).pdf != 0 ||
		metal.evaluate(v3s::constX).projected.r() != 0 ||
		GgxBrdf({}, base, v3s::zero, n).valid())
		fail("GGX matched IOR, invalid normal or hemisphere rejection");

	const auto v = v3s(0.8, 0.6, 0);
	const auto l = v3s(0, 0.8, -0.6);
	const GgxMaterial mixed{0.65, 0.35, 1.46};
	const GgxBrdf brdf(mixed, base, n, v);
	const auto reverse = GgxBrdf(mixed, base, n.inverted(), l);
	if (!near(brdf.evaluate(l).projected.r() / l.y(),
			  reverse.evaluate(v).projected.r() / v.y()))
		fail("GGX BRDF reciprocity or back face orientation");

	for (scalar roughness : {0.0, 0.3, 1.0})
	{
		const auto grazing = v3s(1, 1e-9, 0).unit();
		const GgxBrdf edge({roughness, 1, 1.5}, base, n, grazing);
		const auto e = edge.evaluate(v3s(-1, 1e-9, 0).unit());
		if (!(e.pdf > 0 && std::isfinite(e.pdf) && e.projected.r() > 0 &&
			  std::isfinite(e.projected.r()) && e.projected.r() / e.pdf <= 1.000001))
			fail("GGX grazing reflection is unbounded");
	}

	GgxMaterial brushed{0.55, 1, 1.5};
	brushed.anisotropy = 0.86;
	const GgxBrdf along(brushed, base, n, n);
	brushed.anisotropyRotation = 90;
	const GgxBrdf across(brushed, base, n, n);
	if (!(along.evaluate(v).projected.r() > across.evaluate(v).projected.r()) ||
		!near(along.evaluate(v).projected.r(), across.evaluate(v3s(0, 0.6, 0.8)).projected.r()))
		fail("GGX brush rotation did not exchange highlight axes");
	brushed.anisotropyRotation = 37;
	const GgxBrdf oblique(brushed, base, n, v);
	const GgxBrdf reciprocal(brushed, base, n, l);
	if (!near(oblique.evaluate(l).projected.r() / l.y(),
			  reciprocal.evaluate(v).projected.r() / v.y()))
		fail("anisotropic GGX reciprocity");

	const auto checkSampling = [&](const GgxBrdf &surface) {
		// Integrate PDF mass and reflected energy independently over equal
		// solid angles. Visible facets can reflect below the horizon. Their
		// probability must stay in the sample count as zero contributions.
		scalar mass = 0, energy = 0, moment = 0;
		constexpr int rows = 128, cols = 256;
		for (int y = 0; y < rows; ++y)
		{
			const scalar c = (y + 0.5) / rows;
			const scalar s = std::sqrt(1 - c * c);
			for (int x = 0; x < cols; ++x)
			{
				const scalar phi = 2 * MU::PI * (x + 0.5) / cols;
				const v3s dir(s * std::cos(phi), c, s * std::sin(phi));
				const auto e = surface.evaluate(dir);
				mass += e.pdf;
				moment += dir.x() * e.pdf;
				energy += e.projected.r();
			}
		}
		const scalar area = 2 * MU::PI / (rows * cols);
		MU::seedRand(654, 812);
		constexpr int count = 65536;
		scalar accepted = 0, reflected = 0, offset = 0;
		for (int i = 0; i < count; ++i)
		{
			const auto dir = surface.sample().direction;
			if (!near(dir.length(), 1))
			{
				fail("GGX sample is not a unit vector");
				break;
			}
			if (dir.y() <= 0)
				continue;
			const auto e = surface.evaluate(dir);
			accepted += 1;
			offset += dir.x();
			reflected += e.projected.r() / e.pdf;
		}
		if (!(std::abs(accepted / count - mass * area) < 0.01 &&
			  std::abs(offset / count - moment * area) < 0.01 &&
			  std::abs(reflected / count - energy * area) < 0.01 &&
			  energy * area > 0 && energy * area <= 1))
			fail("GGX sampling disagrees with hemisphere integration");
	};
	checkSampling(brdf);
	checkSampling(oblique);
	brushed.anisotropy = -0.86;
	checkSampling(GgxBrdf(brushed, base, n, v));
}

void testInternalStop()
{
	TripletLens::Settings settings;
	settings.lensFile = std::string(VXR_SOURCE_DIR) + "/data/lenses/garden-44.lens";
	settings.stopZ = 5.54;
	settings.exposure = 420.949423477;
	settings.rotation = 12;
	settings.bladeCurvature = .8;
	constexpr scalar focus = 10.1883757292;
	// The narrow physical gap is between the fourth and fifth faces.
	// Reject stops inside glass, intersecting a cap or outside the lens.
	for (scalar z : {-1., 1., 5.46, 5.62, 14.})
	{
		auto bad = settings;
		bad.stopZ = z;
		try { TripletLens invalid(bad, focus); fail("invalid internal stop accepted"); }
		catch (const std::invalid_argument &) {}
	}
	// Use a deterministic equal-area spiral for a constant radiance field.
	// Sum *all* trials. An acceptance-normalized result would brighten the edges.
	auto measure = [](const TripletLens &lens, scalar x, scalar y) {
		constexpr unsigned count = 131072;
		CompensatedSum flux;
		unsigned passed = 0;
		for (unsigned i = 0; i < count; ++i)
		{
			const auto s = lens.trace(x, y, std::fmod((i+.5)*.61803398874989485, 1.), (i+.5)/count);
			flux.add(s.weight);
			passed += s.weight > 0;
		}
		return std::make_pair(flux.value()/count, scalar(passed)/count);
	};
	for (scalar curvature : {0., .8, 1.})
	{
		settings.bladeCurvature = curvature;
		settings.fullPupil = false;
		TripletLens guided(settings, focus);
		settings.fullPupil = true;
		TripletLens full(settings, focus);
		for (const auto &film : {v3s::zero, v3s(17, -7, 0), v3s(23, 13, 0)})
		{
			const auto [flux, passed] = measure(guided, film.x(), film.y());
			const auto [reference, rate] = measure(full, film.x(), film.y());
			if (!(reference > 0 && std::abs(flux/reference-1) < .008 && passed > 4*rate))
				fail("internal stop sampling changed flux or failed to improve acceptance");
			if (curvature == .8)
				std::cout << "  Garden 44 iris (" << film.x() << ", " << film.y() << ") guided "
						  << flux << " full " << reference << " passing " << passed << " / " << rate << '\n';
		}
		guided.refocus(5.);
		full.refocus(5.);
		const auto a = measure(guided, -18, 4), b = measure(full, -18, 4);
		if (!(std::abs(a.first/b.first-1) < .008)) fail("internal pupil after refocusing");
	}
}

// A point on the film defines a reverse bundle on the plane of focus.
// Measure its geometric radius independently of pixel phase or target size.
void testGardenBundle()
{
	constexpr scalar focus = 10.1883757292;
	TripletLens::Settings settings;
	settings.stopZ = 5.54;
	settings.rotation = 12;
	settings.bladeCurvature = .8;
	settings.lensFile = std::string(VXR_SOURCE_DIR) + "/data/lenses/garden-44.lens";
	settings.sensorWidth = 46.226135742;
	const TripletLens original(settings, focus);
	settings.lensFile = std::string(VXR_SOURCE_DIR) + "/data/lenses/garden-44i.lens";
	settings.sensorWidth = 46.219306558;
	const TripletLens tuned(settings, focus);
	auto radius = [](const TripletLens &lens, scalar fx, scalar fy) {
		const scalar z = focus * lens.mmPerUnit();
		const scalar scale = 3840* lens.fieldScale() / (z*lens.sensorWidth());
		CompensatedSum sum, x, y, rr;
		constexpr unsigned count = 32768;
		for (unsigned i = 0; i < count; ++i)
		{
			const auto ray = lens.trace(-fx*lens.fieldScale(), -fy*lens.fieldScale(),
				std::fmod((i+.5)*.61803398874989485, 1.), (i+.5)/count);
			if (!ray.weight) continue;
			const auto hit = ray.origin + ray.direction*((z-ray.origin.z())/ray.direction.z());
			const scalar dx = (hit.x()-fx*z)*scale, dy = (hit.y()-fy*z)*scale;
			sum.add(ray.weight);
			x.add(dx*ray.weight);
			y.add(dy*ray.weight);
			rr.add((dx*dx+dy*dy)*ray.weight);
		}
		const scalar w = sum.value();
		return std::sqrt(rr.value()/w-(x.value()*x.value()+y.value()*y.value())/(w*w));
	};
	for (const auto &field : {v3s(0,0,0), v3s(.195,0,0), v3s(.39,0,0), v3s(.46,.25,0)})
	{
		const scalar a = radius(original, field.x(), field.y());
		const scalar b = radius(tuned, field.x(), field.y());
		std::cout << "  Reverse bundle (" << field.x() << ", " << field.y() << ") RMS px "
				  << a << " -> " << b << '\n';
		if (!(b < (field.x() == 0 ? .05 : a)))
			fail("Garden 44i internal iris focus or field correction");
	}
}

void testThickSinglet()
{
	TripletLens::Settings settings;
	settings.lensFile = std::string(VXR_SOURCE_DIR) + "/data/lenses/thick-singlet.lens";
	settings.blades = 0;
	settings.exposure = 1;
	constexpr scalar focus = 866;
	const TripletLens lens(settings, focus/settings.mmPerUnit);
	// The plane face has no paraxial power. The 8 mm glass gap
	// contributes a reduced distance of 8/1.5 before the powered face.
	const scalar distance = 1/(1./10-1/(focus-8))-8/1.5;
	const scalar expected = .96*.96*MU::PI*2.25/(distance*distance);
	const auto axis = lens.trace(0, 0, 0, 0);
	if (!(std::abs(lens.effectiveFocalLength()-10) < 1e-12 &&
		  std::abs(lens.sensorDistance()-distance) < 1e-12 &&
		  std::abs(axis.weight-expected) < 1e-14 &&
		  (axis.origin-v3s(0,0,8)).length() < 1e-12 && axis.direction == v3s::constZ))
		fail("thick singlet vertex intersection or axial Fresnel throughput");
	const auto left = lens.trace(0, 0, .5, .16);
	const auto right = lens.trace(0, 0, 0, .16);
	if (!(left.weight > 0 && std::abs(left.weight-right.weight) < 1e-14 &&
		  std::abs(left.origin.x()+right.origin.x()) < 1e-12 &&
		  std::abs(left.direction.x()+right.direction.x()) < 1e-12 &&
		  std::abs((right.origin-v3s(0,0,3)).length()-5) < 1e-12 && right.origin.z() > 3))
		fail("thick singlet symmetric rays should exit through the vertex cap");
	const auto paraxial = lens.trace(0, 0, 0, 1e-10);
	const scalar x = paraxial.origin.x()+(focus-paraxial.origin.z())*paraxial.direction.x()/paraxial.direction.z();
	if (!(paraxial.weight > 0 && std::abs(x) < 1e-9))
		fail("thick singlet paraxial focus");
}

void testTriplet()
{
	TripletLens::Settings settings;
	settings.blades = 0;
	settings.exposure = 1;
	const scalar focus = 10.1883757292;
	TripletLens lens(settings, focus);
	const auto centre = lens.trace(0, 0, 0, 0);
	// Independently calculated first-order transfer through the six faces.
	if (std::abs(lens.effectiveFocalLength()-44.56124021869753) > 1e-10 ||
		std::abs(lens.sensorDistance()-42.391704354899) > 1e-10)
		fail("triplet paraxial calibration");
	scalar transmission = 1;
	for (const auto index : {1.55, 1.79, 1.60})
	{
		const scalar r = (index-1)/(index+1);
		transmission *= (1-r*r)*(1-r*r);
	}
	const scalar expected = transmission * MU::PI * 2.25 /
		(lens.sensorDistance()*lens.sensorDistance());
	if (std::abs(centre.weight-expected) > 1e-14 || std::abs(centre.origin.z()-11.3) > 1e-12 ||
		std::abs(centre.direction.dot(v3s::constZ)-1) > 1e-14)
		fail("triplet axial Fresnel transmission or aperture weight");
	auto intercept = [&](scalar distance, scalar radialSample) {
		const auto s = lens.trace(0, 0, 0, radialSample);
		if (!(s.weight > 0)) fail("axial triplet sample blocked");
		return s.origin.x()+(distance*settings.mmPerUnit-s.origin.z())*s.direction.x()/s.direction.z();
	};
	if (std::abs(intercept(focus, 1e-8)) > 1e-9 || std::abs(intercept(focus, .99)) < .001)
		fail("triplet should focus paraxial rays and retain spherical aberration");
	if (!(lens.trace(18, 0, 0, 0).weight < centre.weight) || lens.trace(100, 0, 0, .9).weight != 0)
		fail("triplet obliquity and barrel clipping");
	lens.refocus(5);
	if (std::abs(intercept(5, 1e-8)) > 1e-9 || lens.sensorDistance() <= 42.4)
		fail("triplet refocus");
	settings.stopDiameter *= .5;
	const auto half = TripletLens(settings, focus).trace(0, 0, 0, 0);
	if (std::abs(half.weight*4-centre.weight) > 1e-14) fail("triplet exposure versus stop area");
	settings.blades = 4;
	const auto square = TripletLens(settings, focus).trace(0, 0, 0, 0);
	if (std::abs(square.weight*MU::PI-half.weight*2) > 1e-14) fail("polygonal stop area");

	// Integrate a single blade sector. The extra area per blade is the
	// area of a circular segment, independent of the sampling map.
	settings.rotation = 19;
	const scalar radius = settings.stopDiameter/2;
	for (const unsigned blades : {3u, 5u, 7u, 64u})
	{
		settings.blades = blades;
		const scalar h = MU::PI/blades;
		for (const scalar k : {.1, .8, .999999})
		{
			settings.bladeCurvature = k;
			const TripletLens curved(settings, focus);
			const scalar angle = std::asin(k*std::sin(h));
			const scalar area = blades*radius*radius*(std::sin(2*h)/2+
				(angle-std::sin(2*angle)/2)/(k*k));
			const scalar arcRadius = radius/k;
			const scalar offset = arcRadius*std::cos(angle)-radius*std::cos(h);
			const scalar azimuth = h + settings.rotation*MU::PI/180;
			const v3s arcCentre(-offset*std::cos(azimuth), -offset*std::sin(azimuth), 0);
			CompensatedSum integral;
			constexpr int samples = 8192;
			for (int i = 0; i < samples; ++i)
			{
				const scalar u = (i+.5)/(samples*blades);
				const auto edge = curved.sampleStop(u, 1);
				if (std::abs((edge.point-arcCentre).length()-arcRadius) > 1e-12 ||
					edge.point.length() > radius+1e-12 || !(edge.inversePdf > 0))
				{
					fail("triplet rounded blade boundary");
					break;
				}
				integral.add(edge.inversePdf);
			}
			if (std::abs(integral.value()/samples/area-1) > 3e-8)
				fail("triplet rounded blade area");
			const auto mid = curved.sampleStop(.5/blades, .25);
			const auto ray = curved.trace(0, 0, .5/blades, 0);
			if (std::abs(ray.weight/half.weight-mid.inversePdf/(MU::PI*radius*radius)) > 1e-12)
				fail("triplet weighted exposure of a curved blade");
		}
	}
	settings.bladeCurvature = 1;
	const auto round = TripletLens(settings, focus).trace(0, 0, .23, .81);
	settings.blades = 0;
	settings.bladeCurvature = 0;
	const auto circle = TripletLens(settings, focus).trace(0, 0, .23, .81);
	if (round.weight != circle.weight || round.direction != circle.direction)
		fail("triplet fully rounded blades should reproduce the disk");
	for (const scalar bad : {-.001, 1.001})
	{
		settings.bladeCurvature = bad;
		try { TripletLens invalid(settings, focus); fail("invalid blade curvature accepted"); }
		catch (const std::invalid_argument &) {}
	}
}

void testDrySand()
{
	const v3s n(0, 1, 0), p(-.132, .093, .014);
	const Color pigment(.8, .5, .25, 1);
	GgxMaterial sand{.45, 0, 1.54};
	sand.sandGrainSize = .001;
	sand.sandSeed = 319;
	MU::seedRand(521, 7);
	const auto next = MU::getRand();
	MU::seedRand(521, 7);
	const GgxBrdf a(sand, pigment, n, n, p);
	if (MU::getRand() != next) fail("dry sand consumed a path draw");
	sand.sandGrainSize *= 2;
	const GgxBrdf b(sand, pigment, n, n, p*2);
	if ((a.normal()-b.normal()).length() != 0 || a.albedo().r() != b.albedo().r() ||
		a.evaluate(n).pdf != b.evaluate(n).pdf)
		fail("grain properties did not scale with material coordinates");
	sand.sandSeed++;
	const GgxBrdf c(sand, pigment, n, n, p*2);
	if ((b.normal()-c.normal()).length() < .0001)
		fail("grain seed did not change facet");
	sand.sandRelief = 0;
	sand.sandQuartzFraction = 1;
	const GgxBrdf crystal(sand, pigment, n, n, p);
	sand.sandQuartzFraction = 0;
	const GgxBrdf eroded(sand, pigment, n, n, p);
	if (crystal.normal().dot(n) != 1 || crystal.albedo().b() <= eroded.albedo().b() ||
		crystal.evaluate(n).projected.r() <= eroded.evaluate(n).projected.r())
		fail("dry crystal should have a paler body and narrower highlight");
	sand.sandRelief = 1;
	for (int i = -64; i <= 64; ++i)
	{
		const auto view = v3s(1, .0001, 0).unit();
		const GgxBrdf edge(sand, pigment, n, view, p*i);
		const auto e = edge.evaluate(n);
		if (!edge.valid() || !(edge.normal().dot(n) > 0) || !(e.pdf > 0) ||
			!std::isfinite(e.projected.r()) || !(edge.albedo().r() >= 0 && edge.albedo().r() <= 1))
			fail("grain became invalid at grazing incidence");
	}
}

void testGgxRoughness()
{
	const v3s p(0.03, -0.41, 0.77);
	GgxMaterial mat{0.43, 1, 1.5};
	if (mat.roughnessAt(p) != mat.roughness)
		fail("roughness variation must be opt-in");

	mat.roughnessScale = 0.08;
	mat.roughnessVariation = 0.25;
	mat.roughnessSeed = 11;
	MU::seedRand(206, 31);
	const scalar expectedDraw = MU::getRand();
	MU::seedRand(206, 31);
	const scalar local = mat.roughnessAt(p);
	if (MU::getRand() != expectedDraw || mat.roughnessAt(p) != local)
		fail("roughness field consumed a path sample or changed at a fixed point");

	scalar low = 1, high = 0, sum = 0;
	for (int i = -256; i < 256; ++i)
	{
		const scalar r = mat.roughnessAt(p + v3s(0.051, -0.039, 0.013) * i);
		low = std::min(low, r);
		high = std::max(high, r);
		sum += r;
	}
	if (!(low >= mat.roughness - mat.roughnessVariation &&
		  high <= mat.roughness + mat.roughnessVariation &&
		  high - low > 0.1 && std::abs(sum / 512 - mat.roughness) < 0.025))
		fail("roughness field lost its range or shifted the base finish");

	auto endpoint = mat;
	endpoint.roughness = local < mat.roughness ? 0 : 1;
	if (endpoint.roughnessAt(p) != endpoint.roughness)
		fail("roughness variation exceeded the physical range");

	const v3s edge(-mat.roughnessScale, 0, 0);
	const v3s dx(1e-9, 0, 0);
	if (!near(mat.roughnessAt(edge - dx), mat.roughnessAt(edge + dx)))
		fail("roughness discontinuity at a negative lattice boundary");

	auto other = mat;
	other.roughnessScale *= 2;
	if (other.roughnessAt(p * 2) != local)
		fail("roughness scale does not follow material units");
	other = mat;
	++other.roughnessSeed;
	if (near(other.roughnessAt(p), local))
		fail("roughness seed did not change the pattern");
	other = mat;
	other.roughnessOctaves = 1;
	if (near(other.roughnessAt(p), local))
		fail("roughness detail ignored the octave count");
	other.roughnessScale = 0;
	if (other.roughnessAt(p) != mat.roughness ||
		mat.roughnessAt(v3s(1e30, 0, 0)) != mat.roughness)
		fail("invalid roughness scale or oversized lattice coordinate");

	// The same local alpha must govern evaluation, density and sampling.
	const auto n = v3s::constY;
	const GgxBrdf varied(mat, Color(1.0), n, n, p);
	const GgxBrdf uniform({local, 1, 1.5}, Color(1.0), n, n);
	MU::seedRand(8, 25);
	const auto sample = varied.sample();
	MU::seedRand(8, 25);
	if (sample.direction != uniform.sample().direction ||
		!near(varied.evaluate(n).pdf, uniform.evaluate(n).pdf) ||
		!near(varied.evaluate(n).projected.r(), uniform.evaluate(n).projected.r()))
		fail("GGX strategies used different local roughness values");

	// Mesh import bakes vertex positions. The finish must follow the mesh
	// through its import transform and any subsequent seating translation.
	const Matrix44 transform{0, 0, -2, 0, 0, 3, 0, 0, 4, 0, 0, 0, 1, -2, 3, 1};
	TriangleMesh mesh;
	mesh.setTransform(transform);
	mesh.open();
	mesh.addVertexTransformed(p);
	const v3s shift(0, 0.75, 0);
	mesh.translate(shift);
	if (!near(mat.roughnessAt(mesh.materialPosition(mesh.vertices().front())), local))
		fail("roughness pattern moved relative to a transformed mesh");
}

void testGgxAlbedo()
{
	const v3s p(0.037, -0.415, 0.779);
	const Color base(0.375, 0.25, 0.125, 1);
	GgxMaterial mat;
	if (mat.albedoAt(p, base).r() != base.r())
		fail("albedo variation must be opt-in");

	mat.albedoVariation = 0.75;
	mat.albedoScale = 0.125;
	mat.albedoSeed = 19;
	MU::seedRand(11, 63);
	const scalar draw = MU::getRand();
	MU::seedRand(11, 63);
	const Color local = mat.albedoAt(p, base);
	if (MU::getRand() != draw || mat.albedoAt(p, base).r() != local.r() ||
		local.r() == base.r())
		fail("procedural albedo changed the sample stream or lost its pattern");

	auto other = mat;
	other.albedoScale *= 2;
	if (other.albedoAt(p * 2, base).r() != local.r())
		fail("albedo scale did not follow material coordinates");
	other.albedoScale = 0;
	if (other.albedoAt(p, base).r() != base.r() ||
		mat.albedoAt(v3s(1e30, 0, 0), base).r() != base.r())
		fail("invalid albedo coordinates must retain the surface color");
	other = mat;
	++other.albedoSeed;
	if (other.albedoAt(p, base).r() == local.r())
		fail("albedo seed did not select another pattern");

	// A second pigment uses one linear mixing fraction across RGB. Check
	// both the untouched regions and the patches across many noise cells.
	other = mat;
	other.albedoColor = Color(0.125, 0.75, 0.125, 1);
	scalar low = 1, high = 0;
	for (int i = -128; i < 128; ++i)
	{
		const auto q = p + v3s(0.051, -0.039, 0.013) * i;
		const Color c = mat.albedoAt(q, Color(1, 0.5, 0.25, 1));
		if (!(c.r() >= 0.25 && c.r() <= 1 && c.g() == c.r() * 0.5 && c.b() == c.r() * 0.25))
			fail("albedo gain clipped a channel or shifted hue");
		const auto pigment = other.albedoAt(q, base);
		const scalar mix = (base.r() - pigment.r()) / 0.25;
		if (!(mix >= 0 && mix <= mat.albedoVariation &&
			  std::abs(pigment.g() - (base.g() + 0.5 * mix)) < 1e-15 && pigment.b() == base.b()))
			fail("albedo pigment exceeded its range or mixed outside linear RGB");
		low = std::min(low, mix);
		high = std::max(high, mix);
	}
	if (low != 0 || high < 0.25)
		fail("second pigment is missing or replaced the entire base");

	other.albedoVariation = 1;
	other.albedoOctaves = 1;
	other.albedoColor = Color(1e-60, -0.25, 2, 1);
	bool covered = false;
	for (int i = 0; i < 256 && !covered; ++i)
	{
		const auto c = other.albedoAt(p + v3s(0.17, 0.23, 0.31) * i, base);
		covered = c.r() == 1e-60 && c.g() == 0 && c.b() == 1;
	}
	if (!covered)
		fail("full pigment coverage lost binary64 precision or reflectance bounds");

	// Texturing a transformed mesh must be equivalent to setting the local
	// color explicitly, for both dielectric diffuse and metal reflectance.
	const Matrix44 transform{0, 0, -2, 0, 0, 3, 0, 0, 4, 0, 0, 0, 1, -2, 3, 1};
	TriangleMesh mesh;
	mesh.setTransform(transform);
	mesh.open();
	const auto n = v3s::constY;
	for (scalar metal : {0.0, 1.0})
	{
		mat.metallic = metal;
		const GgxBrdf varied(mat, base, n, n, transform.transformPoint(p), &mesh);
		const GgxBrdf uniform({mat.roughness, metal, mat.ior}, local, n, n);
		const auto a = varied.evaluate(n), b = uniform.evaluate(n);
		if (std::abs(a.pdf - b.pdf) > 1e-12 ||
			std::abs(a.projected.r() - b.projected.r()) > 1e-12 ||
			std::abs(varied.albedo().g() - local.g()) > 1e-12 || varied.normal() != n)
			fail("GGX evaluation or sampling density ignored the local albedo");
	}
}

void testCopperPatina()
{
	GgxMaterial m{.36, 1, 1.5};
	m.conductor = Conductor::find("copper");
	m.multipleScattering = true;
	m.curvatureStrength = 1;
	m.curvatureRoughness = 0;
	m.copperPatina = .64;
	const auto n = v3s::constY;
	const v3s oblique(.8, .6, 0);
	bool polished = false, oxidized = false;
	for (int i = 0; i < 32; ++i)
	{
		const v3s p(.017*i, -.031*i, .71);
		const GgxBrdf edge(m, Color(.24), n, n, p, nullptr, 1);
		const GgxBrdf cavity(m, Color(.24), n, n, p, nullptr, -1);
		polished |= edge.albedo().r() == m.conductor->normalReflectance().r();
		oxidized |= cavity.albedo().g() > cavity.albedo().r();
		if (edge.albedo().r() < cavity.albedo().r())
			fail("Copper patina increased on a polished edge");
		const GgxBrdf front(m, Color(.24), n, n, p);
		const GgxBrdf side(m, Color(.24), n, oblique, p);
		const auto a = front.evaluate(oblique);
		const auto b = side.evaluate(n);
		if (front.albedo().r() != side.albedo().r() || !(a.pdf > 0 && b.pdf > 0) ||
			!near(a.projected.r()/oblique.y(), b.projected.r()) ||
			!near(a.projected.g()/oblique.y(), b.projected.g()) ||
			!near(a.projected.b()/oblique.y(), b.projected.b()))
			fail("Patina changed with view or lost reciprocity");
	}
	if (!polished || !oxidized) fail("Copper patina lost its material range");
}

void testMineralPatina()
{
	// Independent integration of the original USGS rows with decimal
	// arithmetic, the CIE 2-degree observer, and D65 normalization.
	const auto &profile = PatinaReflectance::usgs();
	auto matches = [](const Color &a, const Color &b) {
		return std::abs(a.r() - b.r()) < 2e-13 && std::abs(a.g() - b.g()) < 2e-13 &&
			   std::abs(a.b() - b.b()) < 2e-13;
	};
	if (!matches(profile.cuprite, Color(.0414971839335398, .03779019741932335, .03657224222102017, 1)) ||
		!matches(profile.malachite, Color(.15088159567585424, .25292135098162931, .18686229754887993, 1)))
		fail("USGS patina reflectance differs from independent D65 integration");

	GgxMaterial m{.96, 1, 1.5};
	m.conductor = Conductor::find("copper");
	m.multipleScattering = true;
	m.copperPatina = 1;
	m.patinaSpectrum = &profile;
	const auto n = v3s::constY;
	const v3s l(.8, .6, 0);
	const Color base(.45);
	bool full = false, partial = false;
	for (int i = 0; i < 128; ++i)
	{
		const v3s p(.017*i, -.031*i, .71);
		const GgxBrdf front(m, base, n, n, p), side(m, base, n, l, p);
		ProjectedLobes lobes;
		const auto a = front.evaluate(l, &lobes), b = side.evaluate(n);
		if (!matches(a.projected / l.y(), b.projected) || !matches(front.albedo(), side.albedo()) ||
			!matches(a.projected, lobes.diffuse + lobes.specular) || !(a.pdf > 0 && b.pdf > 0))
			fail("Measured patina lost reciprocity, lobe separation or sampling support");
		partial |= lobes.specular.r() > 0 && lobes.diffuse.r() > 0;
		if (!matches(front.albedo(), profile.malachite)) continue;
		full = true;
		if (!matches(lobes.specular, Color(0)) ||
			!matches(lobes.diffuse, profile.malachite * (l.y()/MU::PI)) ||
			std::abs(a.pdf - l.y()/MU::PI) > 2e-14)
			fail("Covered copper gained a second reflection or incorrect PDF");

		// This roughness is above the weathering floor, so the original
		// dielectric can be checked independently at the same width.
		auto mixed = m;
		mixed.metallic = .65;
		const GgxBrdf blend(mixed, base, n, n, p);
		auto d = m;
		d.conductor = nullptr;
		d.patinaSpectrum = nullptr;
		d.copperPatina = d.metallic = 0;
		const GgxBrdf substrate(d, base, n, n, p);
		if (!matches(blend.evaluate(l).projected, a.projected * .65 + substrate.evaluate(l).projected * .35))
			fail("Measured deposit changed the original dielectric area");
	}
	if (!full || !partial) fail("Measured patina test missed a coverage regime");
}

void testCurvature()
{
	const v3s n = v3s::constY;
	const Color base(0.25, 0.5, 0.75, 1);
	GgxMaterial mat{0.5, 0.5, 1.5};
	mat.edgeColor = Color(0.75, 0.5, 0.25, 1);
	mat.cavityColor = Color(0, 0.5, 1, 1);
	mat.curvatureRoughness = 0.25;
	mat.curvatureMetallic = 0.5;
	if (mat.hasCurvature() || GgxBrdf(mat, base, n, n, {}, nullptr, 1).albedo().r() != 0.25)
		fail("curvature must be opt-in");
	mat.curvatureStrength = 0.5;
	for (scalar sign : {-1.0, 0.0, 1.0})
	{
		const GgxBrdf varied(mat, base, n, n, {}, nullptr, sign);
		const scalar red = sign > 0 ? 0.5 : sign < 0 ? 0.125 : 0.25;
		const GgxBrdf uniform({0.5 - sign * 0.125, 0.5 + sign * 0.25, 1.5},
							  Color(red, 0.5, 1 - red, 1), n, n);
		const auto a = varied.evaluate(n), b = uniform.evaluate(n);
		if (varied.albedo().r() != red || varied.albedo().b() != 1 - red ||
			varied.normal() != n || a.pdf != b.pdf || a.projected.r() != b.projected.r())
			fail("curvature tint, roughness, metallic or mixture PDF");
	}
	mat.curvatureVariation = 1;
	MU::seedRand(11, 63);
	const scalar draw = MU::getRand();
	MU::seedRand(11, 63);
	scalar low = 1, high = 0;
	for (int i = 0; i < 64; ++i)
	{
		const v3s p(0.03 * i, 0.07, -0.13);
		const auto a = GgxBrdf(mat, base, n, n, p, nullptr, 1).albedo().r();
		const auto b = GgxBrdf(mat, base, n, n.inverted(), p, nullptr, 1).albedo().r();
		if (a != b || !(a >= 0.25 && a <= 0.5))
			fail("uneven wear changed with view or exceeded its mask");
		low = std::min(low, a);
		high = std::max(high, a);
	}
	if (MU::getRand() != draw || high - low < 0.1)
		fail("uneven wear lost its pattern or advanced the sampler");
	mat.curvatureScale = 0;
	if (mat.hasCurvature() || GgxBrdf(mat, base, n, n, {}, nullptr, 1).albedo().r() != 0.25)
		fail("nonpositive curvature scale");

	Sphere ball;
	ball.setRadius(2);
	Cylinder cylinder;
	cylinder.setRadius(1);
	cylinder.setHeight(2);
	if (ball.curvatureMask({}, 2) != 0.5 ||
		cylinder.curvatureMask(hitAt({1, 0, 0}, v3s::constX), 0.5) != 0.2 ||
		cylinder.curvatureMask(hitAt({0, 1, 0}, n), 0.5) != 0 ||
		cylinder.curvatureMask(hitAt({0.75, 1, 0}, n), 0.5) != 0.5)
		fail("sphere or cylinder curvature");
}

void testMeshCurvature()
{
	// Split every corner of an octahedron, as in PLYs with face normals.
	// Its interpolated unit vertex normals give H = +/- 1 / radius.
	for (bool reverse : {false, true})
	{
		auto props = std::make_shared<ImageProperties>(1, 1);
		Scene scene(props, "bvh");
		const auto mesh = scene.createGeometry("", Matrix44::identity44);
		mesh->open();
		for (int x : {-1, 1})
			for (int y : {-1, 1})
				for (int z : {-1, 1})
				{
					mesh->addVertexTransformed({2.0 * x, 0, 0});
					const v3s b(0, 2.0 * y, 0), c(0, 0, 2.0 * z);
					const bool swap = (x * y * z < 0) != reverse;
					mesh->addVertexTransformed(swap ? c : b);
					mesh->addVertexTransformed(swap ? b : c);
				}
		for (unsigned i = 0; i < 24; i += 3)
			mesh->addTriangle(i, i + 1, i + 2).computeArea();
		mesh->close();
		mesh->setColor(Color(0.25));
		const auto shader = scene.createShader();
		GgxMaterial mat{0.5, 0, 1};
		mat.curvatureStrength = 1;
		mat.curvatureScale = 2;
		mat.edgeColor = Color(0.75);
		mat.cavityColor = Color(0.0);
		shader->setGgx(mat);
		mesh->setShader(shader);
		scene.createAmbientLight()->setColor(Color(1.0));
		scene.updateCache();
		vxCompute::RenderProcess renderer(props, 1);
		renderer.setScene(&scene);
		const Ray ray({0.31, 0.43, 4}, v3s::constMinusZ);
		Collision hit;
		Color guide;
		const auto lit = renderer.computeEnergyAndColor(ray, hit, 0, nullptr, &guide);
		const scalar expected = reverse ? 0.125 : 0.5;
		if (hit.m_geo != mesh.get() || std::abs(guide.r() - expected) > 1e-13 ||
			std::abs(lit.r() - expected) > 1e-13 || hit.color().r() != 0.25)
			fail("signed mesh curvature, GGX lighting or first-hit guide");
		const Matrix44 placement{0,0,3,0, 0,3,0,0, -3,0,0,0, 1,5,-2,1};
		const MeshInstance enlarged(mesh, placement);
		Collision copy = hit;
		copy.setPosition(placement.transformPoint(hit.position()));
		if (std::abs(enlarged.curvatureMask(copy, 6) - mesh->curvatureMask(hit, 2)) > 1e-13)
			fail("instance curvature did not follow world scale");
	}
}

void testSmoothNormals()
{
	// A 90-degree fold with split vertices along the common edge. A third
	// face touches only the origin and must never join either corner fan.
	for (scalar angle : {0.0, 55.0, 90.0, 110.0})
	{
		TriangleMesh mesh;
		mesh.setSmoothAngle(angle);
		mesh.open();
		for (const auto &p : {v3s::zero, v3s::constX, v3s::constY,
							  v3s::constX, v3s::zero, v3s::constZ,
							  v3s::zero, v3s::constMinusY, v3s::constMinusZ})
			mesh.addVertexTransformed(p);
		for (unsigned i = 0; i < 9; ++i)
			mesh.addUV({scalar(i == 1), scalar(i == 2)*2});
		for (unsigned i = 0; i < 9; i += 3)
			mesh.addTriangle(i, i + 1, i + 2).computeArea();
		mesh.close();
		const Ray ray({0.25, 0.25, 2}, v3s::constMinusZ);
		Collision hit;
		if (!mesh.testBoundingBox(ray, hit) || !mesh.throwRay(ray, hit))
		{
			fail("missed a triangle at a smooth fold");
			continue;
		}
		if (std::abs(hit.u() - 0.25) > 1e-12 || std::abs(hit.v() - 0.5) > 1e-12)
			fail("UV interpolation across a smooth fold");
		const auto w = 0.75 / std::sqrt(2.0);
		const auto expected = angle >= 90 ? v3s(0, w, 0.25 + w).unit() : v3s::constZ;
		const auto face = mesh.geometricNormal(hit);
		if ((hit.normal() - expected).length() > 1e-12 ||
			(angle > 0 && (!face || *face != v3s::constZ)))
			fail("crease threshold, split edge or corner interpolation");
		if (angle > 90)
		{
			const GgxBrdf brdf({0.3, 0, 1.5}, Color(0.6), hit.normal(), v3s::constZ,
							   hit.position(), &mesh, 0, face ? &*face : nullptr);
			const auto below = v3s(0, 1, -0.1).unit();
			const auto offset = brdf.rayOrigin(hit.position()) - hit.position();
			if (brdf.normal().dot(below) <= 0 || brdf.evaluate(below).pdf != 0 ||
				offset.x() != 0 || offset.y() != 0 || !(offset.z() > 0 && offset.z() < 1e-6))
				fail("smooth shading leaked through the geometric surface");
		}
	}
}

void testConductors()
{
	// Independent references from complex Snell transmission angles and
	// 1 nm CIE/D65 integration. Retain out-of-gamut XYZ projections here.
	struct Reference
	{
		const char *name;
		Color headOn, at60, nearGrazing;
	};
	const Reference refs[] = {
		{"copper", {0.931734308409580, 0.622648396089711, 0.522329695051053, 1},
		 {0.922531771564605, 0.623040445374852, 0.532763991522600, 1},
		 {0.959857399401766, 0.808541396090198, 0.766459693529761, 1}},
		{"bronze", {0.946833545707287, 0.653406229502593, 0.485937416682012, 1},
		 {0.934376723504126, 0.665551379906746, 0.519191098331037, 1},
		 {0.962777599384502, 0.857566138873806, 0.798510419412126, 1}},
		{"gold", {1.037587553714485, 0.728342774417231, 0.364584141680688, 1},
		 {1.020091356424181, 0.737979197586854, 0.400923803765674, 1},
		 {0.992208923399224, 0.892827633768900, 0.724225192649074, 1}},
	};
	auto close = [](const Color &a, const Color &b) {
		return std::abs(a.r() - b.r()) < 1e-14 && std::abs(a.g() - b.g()) < 1e-14 &&
			   std::abs(a.b() - b.b()) < 1e-14;
	};
	// For n = 2, k = 3, the normal-incidence power ratio is 10/18.
	if (Conductor::find("unknown") || Conductor::fresnel(0, 2, 3) != 1 ||
		std::abs(Conductor::fresnel(1, 2, 3) - 10.0 / 18) > 1e-15)
		fail("conductor lookup or Fresnel limits");

	const auto n = v3s::constY;
	const v3s v(std::sqrt(0.75), 0.5, 0), l(-std::sqrt(0.75), 0.5, 0);
	const Color base(0.1, 0.2, 0.3, 1);
	for (const auto &ref : refs)
	{
		const auto *metal = Conductor::find(ref.name);
		if (!metal || !close(metal->integrate(1), ref.headOn) ||
			!close(metal->integrate(0.5), ref.at60) ||
			!close(metal->integrate(0.1), ref.nearGrazing) ||
			!close(metal->reflectance(0), Color(1)))
		{
			fail("measured D65 conductor reference");
			continue;
		}
		for (int i = 0; i <= 1024; ++i)
		{
			const scalar c = i / 1024.0;
			const auto direct = metal->integrate(c), fit = metal->reflectance(c);
			auto valid = [](scalar value, scalar d) {
				return value >= 0 && value <= 1 && std::abs(value - std::clamp(d, 0.0, 1.0)) < 1e-14;
			};
			if (!valid(fit.r(), direct.r()) || !valid(fit.g(), direct.g()) || !valid(fit.b(), direct.b()))
			{
				fail("angular conductor cache accuracy or energy bound");
				break;
			}
		}

		// A white RGB mirror supplies the common GGX D and G factors.
		// Use a non-symmetric light to distinguish V.H from N.V.
		GgxMaterial m{0.5, 1, 1.5};
		const GgxBrdf white(m, Color(1), n, v);
		m.conductor = metal;
		const GgxBrdf bare(m, base, n, v);
		const auto cosine = v.dot((n + v).unit());
		if (!close(bare.evaluate(n).projected, white.evaluate(n).projected * metal->reflectance(cosine)) ||
			!close(bare.evaluate(l).projected, white.evaluate(l).projected * metal->reflectance(0.5)) ||
			!close(bare.albedo(), metal->reflectance(1)) ||
			bare.evaluate(l).pdf != white.evaluate(l).pdf || !bare.sample().specular)
			fail("measured GGX angle, albedo guide or specular sampling");

		m.metallic = 0.4;
		const auto pigment = GgxBrdf({0.5, 0, 1.5}, base, n, v).evaluate(n);
		const auto mix = GgxBrdf(m, base, n, v).evaluate(n);
		const auto reverse = GgxBrdf(m, base, n, n).evaluate(v);
		if (!close(mix.projected, bare.evaluate(n).projected * 0.4 + pigment.projected * 0.6) ||
			!close(mix.projected, reverse.projected / v.y()) || !(mix.pdf > 0))
			fail("conductor coverage or reciprocity");
		m.metallic = 0;
		const auto dielectric = GgxBrdf(m, base, n, v).evaluate(n);
		if (dielectric.pdf != pigment.pdf || !close(dielectric.projected, pigment.projected))
			fail("zero conductor coverage changed dielectric response");
	}
}

void testGgxBump()
{
	const v3s p(0.037, -0.415, 0.779);
	const auto n = v3s::constY;
	// Independently differentiate the scalar noise, including a negative cell.
	v3s derivative;
	MU::noise3(p.x(), p.y(), p.z(), 37, &derivative);
	auto noise = [](const v3s &q) { return MU::noise3(q.x(), q.y(), q.z(), 37); };
	for (const auto &axis : {v3s::constX, n, v3s::constZ})
	{
		const v3s d = axis * 1e-6;
		if (!near(derivative.dot(axis), (noise(p + d) - noise(p - d)) / 2e-6))
			fail("analytic noise gradient disagrees with finite differences");
	}

	GgxMaterial mat{0.43, 1, 1.5};
	if (mat.bumpGradient(p) != v3s::zero)
		fail("GGX bumps must be opt-in");
	mat.bumpStrength = 0.08;
	mat.bumpSeed = 31;
	MU::seedRand(93, 11);
	const auto draw = MU::getRand();
	MU::seedRand(93, 11);
	const v3s g = mat.bumpGradient(p);
	if (g != mat.bumpGradient(p) || MU::getRand() != draw)
		fail("bump pattern is unstable or consumed a path sample");

	auto other = mat;
	other.bumpScale *= 2;
	if (other.bumpGradient(p * 2) != g)
		fail("changing bump size changed the slope at the same material coordinate");
	other = mat;
	++other.bumpSeed;
	if (other.bumpGradient(p) == g)
		fail("bump seed did not change the pattern");
	other = mat;
	other.bumpOctaves = 1;
	if (other.bumpGradient(p) == g)
		fail("bump detail ignored the octave count");
	other.bumpScale = 0;
	if (other.bumpGradient(p) != v3s::zero || mat.bumpGradient(p * 1e30) != v3s::zero)
		fail("invalid bump scale or oversized lattice coordinate");

	const v3s slope(g.x(), 0, g.z());
	const v3s expected = (n - slope).unit();
	const GgxBrdf bumped(mat, Color(1.0), n, n, p);
	if (!(slope.length() > 1e-4 && bumped.normal().distance(expected) < 1e-10 &&
		  bumped.surfaceNormal() == n))
		fail("bump projection changed the surface normal or used a nontangent gradient");
	const GgxBrdf reference({mat.roughness, 1, 1.5}, Color(1.0), expected, n);
	MU::seedRand(37, 92);
	const auto sample = bumped.sample();
	MU::seedRand(37, 92);
	if (!near(sample.direction.distance(reference.sample().direction), 0) ||
		!near(bumped.evaluate(n).pdf, reference.evaluate(n).pdf))
		fail("GGX sampling and density disagree on the bumped shading normal");

	// A light can be above the bump but below the supporting surface.
	const auto below = (slope.inverted() - n * (0.5 * slope.dot(slope))).unit();
	if (!(expected.dot(below) > 0 && bumped.evaluate(below).pdf == 0 &&
		  bumped.evaluate(below).projected.r() == 0))
		fail("bump admitted light through the underlying surface");
	const auto grazing = (slope + n * 1e-9).unit();
	const GgxBrdf edge(mat, Color(1.0), n, grazing, p);
	if (!(edge.valid() && edge.normal().dot(grazing) > 0 && near(edge.normal().length(), 1)))
		fail("bump normal flipped or vanished at grazing incidence");

	const Matrix44 transform{0, 0, -2, 0, 0, 3, 0, 0, 4, 0, 0, 0, 1, -2, 3, 1};
	TriangleMesh mesh;
	mesh.setTransform(transform);
	mesh.open();
	const auto world = transform.transformNormal(n);
	const GgxBrdf placed(mat, Color(1.0), world, world, transform.transformPoint(p), &mesh);
	if (!(placed.normal().distance(transform.transformNormal(expected)) < 1e-9))
		fail("bump tilt did not follow a rotated, nonuniformly scaled mesh");
}

void testMeshInstances()
{
	auto mesh = std::make_shared<TriangleMesh>();
	mesh->setSmoothAngle(60);
	mesh->open();
	for (const auto &p : {v3s::zero, v3s::constX, v3s::constY, v3s::constMinusZ})
		mesh->addVertexTransformed(p);
	mesh->addTriangle(0, 1, 2).computeArea();
	mesh->close();
	const Matrix44 placement{-2,0,1,0, .5,1,0,0, 0,0,4,0, 7,-2,3,1};
	MeshInstance first(mesh, placement), second(mesh, Matrix44::identity44);
	const v3s sample(.25, .25, 0);
	const auto target = placement.transformPoint(sample);
	// Mirroring preserves the source's outward side. The normal stays
	// perpendicular to both transformed edges, even under shear.
	const auto normal = v3s(.5,-.25,1).unit();
	if (&first.source() != &second.source() || !first.bounds().contains(target) ||
		first.materialPosition(target).distance(sample) > 1e-12 ||
		first.materialNormal(normal).unit().distance(v3s::constZ) > 1e-12)
		fail("mesh instance source, bounds or material coordinates");
	Ray ray(target + normal * 2, normal.inverted());
	Collision hit;
	if (!first.throwRay(ray, hit) || hit.position().distance(target) > 1e-12 ||
		hit.normal().distance(normal) > 1e-12 || hit.m_primitiveId != 0 ||
		first.geometricNormal(hit).value_or(v3s::zero).distance(normal) > 1e-12)
		fail("transformed instance hit, shading or geometric normal");
	ray.setLength(1.99);
	if (first.hasCollision(ray)) fail("shadow beyond the light hit an instance");
	ray.setLength(2.01);
	if (!first.hasCollision(ray)) fail("shadow missed scaled instance");
	if (!first.throwRay(Ray(target - normal * .01, normal, VisionType::kInterior), hit) ||
		hit.position().distance(target) > 1e-12)
		fail("interior ray missed the instance exit");
}

void testPlaneHits()
{
	const v3s target(3, -2, 6), direction(1, 2, -3);
	auto check = [&](const Plane &plane, const v3s &normal, scalar u, scalar v) {
		Collision hit;
		for (const auto &d : {direction, direction.inverted()})
		{
			const Ray ray(target - d, d);
			if (!plane.hasCollision(ray) || !plane.throwRay(ray, hit) ||
				hit.m_plane != &plane || !hit.isValid() || hit.normal() != normal ||
				!(hit.position().distance(target) < 1e-12) ||
				!near(hit.u(), u) || !near(hit.v(), v))
				fail("translated plane hit, surface identity or UV mapping");
		}
		v3s tangent, bitangent;
		plane.uvAxes(normal, tangent, bitangent);
		for (const auto &ray : {Ray(target - direction, direction.inverted()),
								Ray(target + normal, tangent), Ray(target, direction)})
			if (plane.hasCollision(ray) || plane.throwRay(ray, hit))
				fail("plane accepted a backward, parallel or zero-distance hit");
	};

	Plane x(Plane::type::kX), y(Plane::type::kY), z(Plane::type::kZ);
	x.setX(target.x());
	y.setY(target.y());
	z.setZ(target.z());
	check(x, v3s::constX, 6, -2);
	check(y, v3s::constY, 3, 6);
	check(z, v3s::constZ, 3, -2);

	Plane freePlane(Plane::type::kFree);
	freePlane.setPointA({2, -5, 6});
	freePlane.setPointB({2, -4, 6});
	freePlane.setPointC({1, -5, 6});
	check(freePlane, v3s::constZ, 3, -1);
	freePlane.setPointC(freePlane.pointA());
	if (freePlane.hasCollision(Ray(target - direction, direction)))
		fail("degenerate free plane should have no intersections");
}

void testGgxLighting()
{
	// A constant white dome makes the expected value independent of the
	// scene assets. A unit conductor at alpha=1 and normal incidence has
	// directional reflectance integral_0^1 x/(1+x) dx = 1 - log(2).
	struct White : Image
	{
		White() : Image("") {}
		Color compute(const Collision &) const override { return Color(1.0); }
	};
	struct TestScene : Scene
	{
		using Scene::Scene;
		void addWhiteDome()
		{
			auto white = std::make_shared<White>();
			m_domes.push_back(std::make_shared<Dome>(white));
			dome()->setLightImage(white);
		}
	};
	auto props = std::make_shared<ImageProperties>(1, 1);
	TestScene scene(props);
	const auto shader = scene.createShader();
	shader->setGgx({1, 1, 1.5});
	const auto floor = scene.createPlane(Plane::type::kY);
	floor->setColor(Color(1.0));
	floor->setShader(shader.get());
	vxCompute::RenderProcess renderer(props, 1);
	renderer.setScene(&scene);
	const Ray ray(v3s(0, 0.1, 0), v3s::constMinusY);
	Collision hit;
	scene.addWhiteDome();
	for (bool mis : {false, true})
	{
		renderer.setMis(mis);
		MU::seedRand(11, 37);
		scalar sum = 0;
		constexpr int count = 32768;
		for (int i = 0; i < count; ++i)
			sum += renderer.computeEnergyAndColor(ray, hit, i % 2).r();
		if (!(std::abs(sum / count - (1 - std::log(2.0))) < 0.008))
			fail("GGX white furnace disagrees with the analytic result");
	}

	// Independent solid-angle integration checks the table and its
	// normalization without reusing the visible-normal proposal.
	GgxMaterial multiple{1, 1, 1.5};
	multiple.multipleScattering = true;
	for (scalar rough : {0.48, 0.73, 1.0})
		for (scalar mu : {0.25, 0.61, 1.0})
		{
			multiple.roughness = rough;
			const v3s view(std::sqrt(1 - mu * mu), mu, 0);
			const GgxBrdf surface(multiple, Color(1.0), v3s::constY, view);
			scalar energy = 0;
			constexpr int steps = 256;
			for (int j = 0; j < steps; ++j)
			{
				const scalar y = (j + 0.5) / steps, r = std::sqrt(1 - y * y);
				for (int k = 0; k < steps; ++k)
				{
					const scalar phi = MU::PI * (k + 0.5) / steps;
					const v3s light(r * std::cos(phi), y, r * std::sin(phi));
					energy += surface.evaluate(light).projected.r();
				}
			}
			energy *= 2 * MU::PI / (steps * steps);
			std::cout << "  GGX multiple furnace " << rough << " " << mu << " " << energy << "\n";
			if (!(std::abs(energy - 1) < 0.003))
				fail("GGX multiple scattering lost or created energy");
		}
	multiple.conductor = Conductor::find("copper");
	const v3s oblique(0.8, 0.6, 0);
	const GgxBrdf front(multiple, Color(1.0), v3s::constY, v3s::constY);
	const GgxBrdf side(multiple, Color(1.0), v3s::constY, oblique);
	const auto copper = front.evaluate(oblique).projected / oblique.y();
	if (!near(copper.r(), side.evaluate(v3s::constY).projected.r()) ||
		!(copper.r() > copper.b() && copper.r() < 1 / MU::PI))
		fail("multiple scattering copper reciprocity or absorption");

	// With the sky obscured, only the point light should contribute.
	auto ceiling = scene.createPlane(Plane::type::kY);
	ceiling->setY(2);
	auto light = scene.createPointLight();
	light->setPosition(0, 1, 0);
	light->setColor(Color(1.0));
	light->setIntensity(4);
	if (!near(renderer.computeEnergyAndColor(ray, hit, 0).r(), 1 / MU::PI))
		fail("GGX direct light or blocker beyond the lamp");

	// Move the camera and lamp together. Only the finish at the hit changes.
	const GgxMaterial varied{0.43, 1, 1.5, 0.25, 0.08, 4, 11};
	shader->setGgx(varied);
	const v3s p(0.36, 0, -0.15);
	const Ray offsetRay(p + v3s(0, 0.1, 0), v3s::constMinusY);
	light->setPosition(p + v3s::constY);
	const scalar r = varied.roughnessAt(p);
	if (!near(renderer.computeEnergyAndColor(offsetRay, hit, 0).r(), 1 / (MU::PI * r * r * r * r)))
		fail("GGX direct light did not use the roughness at the plane hit");

	auto textured = varied;
	textured.bumpStrength = 0.1;
	shader->setGgx(textured);
	const auto n = v3s::constY;
	const GgxBrdf surface(textured, Color(1.0), n, n, p);
	v3s guide;
	const auto lit = renderer.computeEnergyAndColor(offsetRay, hit, 0, &guide);
	if (!near(lit.r(), 4 * surface.evaluate(n).projected.r()) ||
		!near(guide.distance(surface.normal()), 0) || hit.normal() != n || guide == n)
		fail("bump direct light, denoiser guide or original hit normal");

	ceiling->setY(0.5);
	if (!near(renderer.computeEnergyAndColor(offsetRay, hit, 0).r(), 0))
		fail("GGX point light ignored an occluder");

	// Two parallel, index-matched diffuse surfaces have a deterministic
	// bounce in constant ambient light. A dome PDF on that hit would dim it.
	light->setIntensity(0);
	scene.createAmbientLight()->setColor(Color(1.0));
	shader->setGgx({0.5, 0, 1});
	ceiling->setShader(shader.get());
	floor->setColor(Color(0.5));
	ceiling->setColor(Color(0.25));
	for (bool mis : {false, true})
	{
		renderer.setMis(mis);
		if (!near(renderer.computeEnergyAndColor(ray, hit, 0).r(), 0.5) ||
			!near(renderer.computeEnergyAndColor(ray, hit, 1).r(), 0.625))
			fail("GGX indirect light was lost or weighted against the dome");
	}

	// The guide carries unlit reflectance, even when a second bounce adds
	// light. The original surface color and the other plane stay unchanged.
	GgxMaterial pigment{0.5, 0, 1};
	pigment.albedoVariation = 0.75;
	const auto painted = scene.createShader();
	painted->setGgx(pigment);
	floor->setShader(painted.get());
	const Color expected = pigment.albedoAt(p, Color(0.5));
	Color albedo;
	const auto bounced = renderer.computeEnergyAndColor(offsetRay, hit, 1, &guide, &albedo);
	if (expected.r() == 0.5 || !near(albedo.r(), expected.r()) ||
		!near(bounced.r(), 1.25 * expected.r()) || hit.color().r() != 0.5)
		fail("GGX bounce, first-hit albedo guide or original color disagreed");
}

} // namespace

void testAreaLights()
{
	{
		AreaLight panel;
		panel.setColor(Color(1.0));
		panel.setIntensity(2);
		panel.setComputeShadows(false);
		panel.setSamples(1);
		panel.setMinX(-1);
		panel.setMaxX(1);
		panel.setMinY(-.5);
		panel.setMaxY(.5);
		Matrix44 place = Matrix44::identity44;
		place.setOrigin(v3s(0, 3, 0));
		panel.setTransform(place);
		const v3s up(0, 1, 0);
		const auto hit = hitAt(v3s::zero, up);
		const Ray down(up, up.inverted());
		const GgxBrdf brdf({.42, 0, 1.5}, Color(1.0), up, up);
		v3s delta;
		Color Le;
		scalar pdf;
		MU::seedRand(331, 5);
		if (!panel.sampleConnection(v3s::zero, delta, Le, pdf))
			fail("Rectangle rejected a facing receiver");
		const auto dir = delta.unit();
		const auto geometry = 2 * dir.y() / delta.dot(delta);
		if (std::abs(pdf * geometry - 1) > 1e-12)
			fail("Rectangle solid-angle density disagrees with its projected area");
		MU::seedRand(331, 5);
		const auto lambert = panel.acummulationLight(down, hit);
		MU::seedRand(331, 5);
		const auto ggx = panel.acummulationLight(down, hit, &brdf);
		if (std::abs(lambert.r() - 2 * geometry * dir.y() / MU::PI) > 1e-12 ||
			std::abs(ggx.r() - 2 * geometry * brdf.evaluate(dir).projected.r()) > 1e-12)
			fail("Area light disagrees with projected solid angle");
	}
	MU::seedRand(4242, 7);

	auto makeLamp = [](AreaLight &lamp) {
		lamp.setColor(Color(1, 1, 1, 1));
		lamp.setIntensity(1);
		lamp.setSamples(1);
		lamp.setComputeShadows(false);
		lamp.setMinX(3);
		lamp.setMaxX(3);
		lamp.setMinY(0);
		lamp.setMaxY(0);
	};

	{
		AreaLight lamp;
		makeLamp(lamp);
		Matrix44 place = Matrix44::identity44;
		place.setOrigin(v3s(0, 2, 0));
		lamp.setTransform(place);

		const Ray side(v3s(0, 1, 0), v3s(-1, 0, 0));
		const auto lit =
			lamp.acummulationLight(side, hitAt(v3s(0, 0, 0), v3s(1, 0, 0)));
		if (lit.r() <= 0)
			fail("unrotated area light did not light a wall facing the sample");
	}

	{
		AreaLight lamp;
		makeLamp(lamp);
		// Maya yaw 90: local +X maps to world -Z, so the sample leaves +X.
		Matrix44 yaw{0.0, 0.0, -1.0, 0.0, 0.0, 1.0, 0.0, 0.0,
					 1.0, 0.0, 0.0,  0.0, 0.0, 2.0, 0.0, 1.0};
		lamp.setTransform(yaw);

		const Ray side(v3s(0, 1, 0), v3s(-1, 0, 0));
		const auto facingX =
			lamp.acummulationLight(side, hitAt(v3s(0, 0, 0), v3s(1, 0, 0)));
		if (facingX.r() != 0 || facingX.g() != 0 || facingX.b() != 0)
			fail("yawed area light still lit a wall that no longer faces the sample");

		const auto facingMinusZ =
			lamp.acummulationLight(side, hitAt(v3s(0, 0, 0), v3s(0, 0, -1)));
		if (facingMinusZ.r() <= 0)
			fail("yawed area light did not light the wall facing the rotated sample");

		lamp.setMinX(2.9);
		lamp.setMaxX(3.1);
		lamp.setMinY(-0.1);
		lamp.setMaxY(0.1);
		const GgxBrdf wall({0.5, 0, 1.5}, Color(1), v3s(0, 0, -1), v3s(0, 0, -1));
		const auto ggx =
			lamp.acummulationLight(side, hitAt(v3s(0, 0, 0), v3s(0, 0, -1)), &wall);
		if (ggx.r() <= 0)
			fail("yawed area light did not light a GGX wall facing the rotated sample");
	}

	{
		AreaLight lamp;
		lamp.setColor(Color(1, 1, 1, 1));
		lamp.setIntensity(1);
		lamp.setSamples(32);
		lamp.setComputeShadows(false);
		lamp.setMinX(-2);
		lamp.setMaxX(2);
		lamp.setMinY(0);
		lamp.setMaxY(0);
		Matrix44 place = Matrix44::identity44;
		place.setOrigin(v3s(0, 3, 0));
		lamp.setTransform(place);

		const Ray side(v3s(0, 1, 0), v3s(-1, 0, 0));
		const auto lit =
			lamp.acummulationLight(side, hitAt(v3s(0, 0, 0), v3s(1, 0, 0)));
		if (lit.r() <= 0)
			fail("legacy area light samples missed the positive X half of the rectangle");
	}

	{
		auto props = std::make_shared<ImageProperties>(1, 1);
		Scene scene(props);
		auto lamp = scene.createAreaLight();
		lamp->setColor(Color(1, 1, 1, 1));
		lamp->setIntensity(1);
		lamp->setSamples(1);
		lamp->setComputeShadows(true);
		lamp->setMinX(0);
		lamp->setMaxX(0);
		lamp->setMinY(0);
		lamp->setMaxY(0);
		Matrix44 place = Matrix44::identity44;
		place.setOrigin(v3s(0, 2, 0));
		lamp->setTransform(place);

		const Ray down(v3s(0, 1, 0), v3s(0, -1, 0));
		const auto open =
			lamp->acummulationLight(down, hitAt(v3s(0, 0, 0), v3s(0, 1, 0)));
		if (open.r() <= 0)
			fail("area light with a clear path did not light the surface");

		auto blocker = scene.createPlane(Plane::type::kY);
		blocker->setY(1);
		const auto shadowed =
			lamp->acummulationLight(down, hitAt(v3s(0, 0, 0), v3s(0, 1, 0)));
		if (shadowed.r() != 0 || shadowed.g() != 0 || shadowed.b() != 0)
			fail("area light ignored a blocker between the surface and the sample");

		blocker->setY(3);
		const auto behind =
			lamp->acummulationLight(down, hitAt(v3s(0, 0, 0), v3s(0, 1, 0)));
		if (behind.r() <= 0)
			fail("area light treated geometry behind the sample as a shadow");
	}
}

void testFractures()
{
	const std::string ply = "/tmp/vxr_fracture_test.ply";
	{
		std::ofstream out(ply);
		out << "ply\nformat ascii 1.0\n"
			   "element vertex 5\n"
			   "property float x\nproperty float y\nproperty float z\n"
			   "element face 0\nproperty list uchar int vertex_indices\n"
			   "end_header\n"
			   "0 0 0\n"
			   "0.01 0 0\n"
			   "0.08 0 0\n"
			   "0 0.08 0\n"
			   "0 0 0.08\n";
	}

	std::vector<v3s> points;
	std::vector<v3s> normals;
	if (!FractureImporter::readPoints(ply, points, &normals) || points.size() != 5)
	{
		fail("fracture importer did not read the PLY vertices");
		return;
	}

	FractureCloud cloud;
	cloud.setRadius(0.02);
	cloud.setMinDistance(0.04);
	cloud.setHost({0, 0, 0}, 0.25, 0.8);
	cloud.setPoints(points);
	if (cloud.pointCount() < 3 || cloud.pointCount() > 4)
		fail("fracture thinning kept the wrong number of points");
	for (std::size_t i = 0; i < cloud.centers().size(); ++i)
	{
		if ((cloud.centers()[i] - v3s(0, 0, 0)).length() + cloud.radius() > 0.25 + 1e-9)
			fail("a fracture sphere left the host glass");
		for (std::size_t j = i + 1; j < cloud.centers().size(); ++j)
		{
			if ((cloud.centers()[i] - cloud.centers()[j]).length() + 1e-9 < 0.04)
				fail("fracture points closer than minDistance survived");
		}
	}

	const auto &c = cloud.centers().front();
	const Ray ray(c + v3s(0, 0, -1), v3s(0, 0, 1));
	Collision hit;
	if (cloud.throwRay(ray, hit) != 1 || !hit.isValid())
		fail("a ray missed a fracture bounding sphere");
	else if (std::fabs((hit.position() - c).length() - cloud.radius()) > 1e-6)
		fail("fracture hit was not on the bounding sphere");

	const Ray inside(c, v3s(1, 0, 0));
	Collision exitHit;
	if (cloud.throwRay(inside, exitHit) != 1)
		fail("a ray starting inside a fracture missed the exit");

	Lambert shader;
	shader.setMicrofracture(true);
	if (!shader.microfracture())
		fail("microfracture shader flag did not stay set");

	// At normal incidence a 1.5:1 interface reflects 1/25. The sum of
	// both boundaries and all successive round trips is 1/13.
	if (std::abs(FractureCloud::gapReflectance(1, 1.5, 1) - 1.0/13) > 1e-14 ||
		FractureCloud::gapReflectance(0.7, 1.5, 1) != 1 ||
		FractureCloud::gapReflectance(0, 1.5, 1.5) != 0)
		fail("air gap normal incidence, total reflection or index match");
	for (int j = 0; j <= 1000; ++j)
	{
		const scalar c = j / 1000.0;
		const scalar r = FractureCloud::gapReflectance(c, 1.5, 1);
		if (!(r >= 0 && r <= 1) || r != FractureCloud::gapReflectance(-c, 1.5, 1))
			fail("air gap reflectance range or orientation");
	}
	auto material = std::make_shared<Lambert>();
	material->setMicrofracture(true);
	material->setIor(1);
	FractureCloud cluster;
	cluster.setShader(material);
	cluster.setRadius(0.01);
	cluster.setPoints({v3s(0,0,0)});
	Ray probe({0,0,-1}, {0,0,1});
	if (cluster.hasCollision(probe))
		fail("index matched cracks should disappear");
	probe.setIor(1.5);
	Collision facet;
	if (!cluster.throwRay(probe, facet) || facet.position().length() >= cluster.radius() ||
		std::abs(facet.normal().length()-1) > 1e-12)
		fail("expected a finite facet inside the acceleration bound");
	Ray rim({0.0099,0,-1}, {0,0,1});
	rim.setIor(1.5);
	if (cluster.hasCollision(rim))
		fail("empty space near the fracture bound should be transparent");
}

void testPhysicalAreaAndFog()
{
	{
		AreaLight lamp;
		lamp.setMinX(-1);
		lamp.setMaxX(1);
		lamp.setMinY(-1);
		lamp.setMaxY(1);
		Matrix44 place = Matrix44::identity44;
		place.setOrigin(v3s(0, 2, 0));
		lamp.setTransform(place);
		if (!(lamp.worldArea() > 3.9 && lamp.worldArea() < 4.1))
			fail("unit area light did not keep a world area of 4");
		const Ray hitRay(v3s(0, 0, 0), v3s(0, 1, 0));
		Collision hit;
		if (lamp.throwRay(hitRay, hit) != 1 || std::abs(hit.position().y() - 2) > 1e-9)
			fail("area light missed a ray aimed at its rectangle");
		const Ray missRay(v3s(3, 0, 0), v3s(0, 1, 0));
		if (lamp.throwRay(missRay, hit) == 1)
			fail("area light reported a hit outside its rectangle");
		const scalar pdf = lamp.pdfSa(v3s(0, 0, 0), v3s(0, 2, 0));
		if (!(pdf > 0))
			fail("area light solid-angle PDF was not positive");
	}

	{
		auto props = std::make_shared<ImageProperties>(1, 1);
		struct FogScene : Scene
		{
			using Scene::Scene;
			void addFog()
			{
				m_volumes.emplace_back(v3s(-2, -2, -2), v3s(2, 2, 2), v3s::zero);
				m_volumes.back().setScattering({0.2, 0.2, 0.2}, 0);
			}
		};
		FogScene scene(props);
		scene.addFog();
		auto lamp = scene.createAreaLight();
		lamp->setColor(Color(1, 1, 1, 1));
		lamp->setIntensity(4);
		lamp->setMinX(-0.4);
		lamp->setMaxX(0.4);
		lamp->setMinY(-0.4);
		lamp->setMaxY(0.4);
		Matrix44 place = Matrix44::identity44;
		place.setOrigin(v3s(0, 1.2, 0));
		lamp->setTransform(place);
		MU::seedRand(19, 3);
		const auto lit = scene.propagate(Color::zero, Ray(v3s(0, -1.5, 0), v3s(0, 1, 0)), 3);
		if (!(lit.r() > 0 && lit.g() > 0 && lit.b() > 0))
			fail("area light did not scatter in fog without a dome");
	}
}

void testWarmLights()
{
	const Color candle = Colorimetry::incandescent(2200);
	const Color tungsten = Colorimetry::incandescent(2700);
	const Color halogen = Colorimetry::incandescent(3200);
	const Color day = Colorimetry::incandescent(6500);
	if (!(candle.r() > candle.g() && candle.g() > candle.b() && candle.b() > 0))
		fail("2200 K incandescent spectrum was not warm");
	if (!(tungsten.b() > candle.b() && halogen.b() > tungsten.b() && day.b() > halogen.b()))
		fail("hotter incandescent temperatures did not gain blue");
	if (!(day.r() < tungsten.r()))
		fail("6500 K stayed as red as household tungsten");

	{
		AreaLight lamp;
		lamp.setColor(Color(1, 1, 1, 1));
		lamp.setIntensity(1);
		lamp.setSamples(1);
		lamp.setComputeShadows(false);
		lamp.setMinX(0);
		lamp.setMaxX(0);
		lamp.setMinY(0);
		lamp.setMaxY(0);
		lamp.setTemperature(2700);
		Matrix44 place = Matrix44::identity44;
		place.setOrigin(v3s(0, 2, 0));
		lamp.setTransform(place);
		const Ray down(v3s(0, 1, 0), v3s(0, -1, 0));
		const auto lit = lamp.acummulationLight(down, hitAt(v3s(0, 0, 0), v3s(0, 1, 0)));
		if (!(lit.r() > lit.g() && lit.g() > lit.b() && lit.b() > 0))
			fail("2700 K area light did not warm a facing surface");
	}

	{
		SpotLight spot;
		spot.setColor(Color(1, 1, 1, 1));
		spot.setIntensity(2);
		spot.setComputeShadows(false);
		spot.setTemperature(2700);
		Matrix44 place = Matrix44::identity44;
		place.setOrigin(v3s(0, 3, 0));
		spot.setTransform(place);
		spot.setOrientation(v3s(0, -1, 0));
		spot.setCone(0.2, 0.4);
		const Ray down(v3s(0, 1, 0), v3s(0, -1, 0));
		const auto lit = spot.acummulationLight(down, hitAt(v3s(0, 0, 0), v3s(0, 1, 0)));
		if (!(lit.r() > lit.g() && lit.g() > lit.b()))
			fail("2700 K spot light did not warm the surface inside its cone");
		const v3s up(0, 1, 0);
		const GgxBrdf brdf({.4, 0, 1.5}, Color(1.0), up, up);
		const auto ggx = spot.acummulationLight(down, hitAt(v3s::zero, up), &brdf);
		const auto far = hitAt(v3s(0, -3, 0), up);
		if (!(ggx.r() > 0) ||
			!near(spot.acummulationLight(down, far).r() * 4, lit.r()) ||
			!near(spot.acummulationLight(down, far, &brdf).r() * 4, ggx.r()))
			fail("Spotlight distance falloff disagrees with inverse square");
		v3s delta;
		scalar pdf;
		Color Le;
		if (!spot.sampleConnection(v3s::zero, delta, Le, pdf) || pdf != 0 ||
			!near(Le.r() / delta.dot(delta), lit.r() * MU::PI))
			fail("Spotlight volume and surface factors disagree");
		PointLight point;
		point.setComputeShadows(false);
		point.setTransform(place);
		point.setIntensity(2);
		point.setColor(Color(1.0));
		point.setTemperature(2700);
		const auto receiver = hitAt(v3s::zero, up);
		if (!near(lit.r(), 2 * tungsten.r() / (9 * MU::PI)) ||
			!near(point.acummulationLight(down, receiver).r(), lit.r()) ||
			!near(point.acummulationLight(down, far).r() * 4, lit.r()) ||
			!near(point.acummulationLight(down, far, &brdf).r() * 4, ggx.r()))
			fail("Point and on-axis spot disagree with radiant intensity / (pi * r^2)");
		const auto tilted = hitAt(v3s::zero, v3s(std::sqrt(.75), .5, 0));
		if (!near(point.acummulationLight(down, tilted).r() * 2, lit.r()) ||
			point.acummulationLight(down, hitAt(v3s(0,3,0),up)).r() != 0)
			fail("Point receiver cosine or zero-distance rejection failed");
		DirectLight direct;
		direct.setColor(Color(1.0));
		direct.setIntensity(2);
		direct.setComputeShadows(false);
		direct.setOrientation(v3s(0, -1, 0));
		if (!near(direct.acummulationLight(down, receiver).r(), 2 / MU::PI) ||
			!near(direct.acummulationLight(down, far).r(), 2 / MU::PI))
			fail("Directional light must stay constant with distance");
		for (const auto &rgb : {candle, tungsten, halogen, day})
			if (!near(.2126 * rgb.r() + .7152 * rgb.g() + .0722 * rgb.b(), 1))
				fail("Kelvin changed the normalized luminance");
		const auto missed =
			spot.acummulationLight(down, hitAt(v3s(4, 0, 0), v3s(0, 1, 0)));
		if (missed.r() != 0 || missed.g() != 0 || missed.b() != 0)
			fail("spot light lit a surface outside its cone");
	}
}

int ShaderUnitTest::run()
{
	std::cout << "== shaders: color, reflection, GGX, white furnace, lights\n";
	g_fails = 0;
	testRadiancePrecision();
	testAdaptiveBudget();
	testSphereManifold();
	testCausticCone();
	testRenderWorkers(67, 13, true);
	testRenderWorkers(67, 13, false, true);
	testRenderWorkers(2, 17);   // More workers than columns.
	testRenderWorkers(67, 13);  // Partial final spans.
	testGgx();
	testSubsurface();
	testRoughBoundary();
	testFogTransport();
	testMedium();
	testConductors();
	testGgxRoughness();
	testDrySand();
	testTriplet();
	testThickSinglet();
	testInternalStop();
	testGardenBundle();
	testGgxAlbedo();
	testCopperPatina();
	testMineralPatina();
	testCurvature();
	testMeshCurvature();
	testSmoothNormals();
	testGgxBump();
	testPlaneHits();
	testMeshInstances();
	testGgxLighting();
	testAreaLights();
	testWarmLights();
	testPhysicalAreaAndFog();
	testFractures();

	{
		const Color a(1, 0, 0, 0);
		const Color b(0, 1, 0.25, 1);
		const Color mid = MU::lerp(a, b, scalar(0.5));
		if (!near(mid.r(), scalar(0.5)) || !near(mid.g(), scalar(0.5)) ||
			!near(mid.b(), scalar(0.125)) || !near(mid.alpha(), scalar(0.5)))
		{
			fail("color lerp wrote blue into alpha");
		}
	}

	{
		if (MU::filmic(0) != scalar(0.0) || MU::filmic(-2) != scalar(0.0))
		{
			fail("filmic shoulder let a dark value through");
		}
		const scalar mid = MU::filmic(1);
		const scalar hot = MU::filmic(4);
		if (!(mid > scalar(0.6) && mid < scalar(0.95) && hot > mid &&
			  hot < scalar(1.0) && MU::filmic(40) == scalar(1.0)))
		{
			fail("filmic shoulder did not compress a highlight");
		}
		const scalar encoded = MU::srgbEncode(scalar(0.18));
		if (!(encoded > scalar(0.45) && encoded < scalar(0.48)))
		{
			fail("sRGB encode of mid grey landed outside the display range");
		}
		const Color sun = MU::displayColor(Color(8, 2, 0.4, 1));
		if (!(sun.r() > sun.g() && sun.g() > sun.b() && sun.r() <= scalar(1.0)))
		{
			fail("display grade washed the sun out to white");
		}
	}

	{
		const scalar a = MU::noise3(0.2, 0.4, 0.8);
		const scalar b = MU::noise3(0.2, 0.4, 0.8);
		const scalar c = MU::noise3(4.2, 1.7, -2.0);
		if (!near(a, b) || a < scalar(0.0) || a > scalar(1.0) || c < scalar(0.0) ||
			c > scalar(1.0))
		{
			fail("3D noise left 0..1 or was not stable");
		}
	}

	{
		const Color a = Color::indexColor(0);
		const Color b = Color::indexColor(2);
		const Color c = Color::indexColor(9);
		if (near(a.r(), b.r()) && near(a.g(), b.g()) && near(a.b(), b.b()))
		{
			fail("brick colors 0 and 2 are the same");
		}
		if (!(c.b() > c.r() && c.b() > c.g()))
		{
			fail("brick color 9 is not the blue slot");
		}
	}

	{
		const v3s dir = v3s(0.3, 0.4, 0.8).unit();
		const v3s back = MU::directionFromDomeUv(MU::normalToCartesian(dir));
		if (dir.dot(back) < scalar(0.999))
		{
			fail("dome uv does not map back to the same direction");
		}
	}

	{
		const auto bounced = MU::reflect(v3s(0, -1, 0), v3s(0, 1, 0));
		if (!near(bounced.x(), 0) || !near(bounced.y(), 1) || !near(bounced.z(), 0))
		{
			fail("a downward ray on an upward normal did not reflect upward");
		}

		const auto i = v3s(1, -1, 0).unit();
		const auto grazed = MU::reflect(i, v3s(0, 1, 0));
		const auto expect = v3s(1, 1, 0).unit();
		if (!near(grazed.x(), expect.x()) || !near(grazed.y(), expect.y()) ||
			!near(grazed.z(), expect.z()))
		{
			fail("45 degree reflection is not the mirror of the incoming ray");
		}
	}

	{
		PointLight lamp;
		lamp.setColor(Color(1, 1, 1, 1));
		lamp.setIntensity(2);
		lamp.setComputeShadows(false);
		lamp.setPosition(v3s(0, 3, 0));

		const Ray down(v3s(0, 1, 0), v3s(0, -1, 0));
		const auto lit = lamp.acummulationLight(down, hitAt(v3s(0, 0, 0), v3s(0, 1, 0)));
		if (lit.r() <= 0 || lit.g() <= 0 || lit.b() <= 0)
		{
			fail("point light with shadows off did not light a facing surface");
		}

		const auto back =
			lamp.acummulationLight(down, hitAt(v3s(0, 0, 0), v3s(0, -1, 0)));
		if (back.r() != 0 || back.g() != 0 || back.b() != 0)
		{
			fail("point light lit a surface facing away from it");
		}
	}

	{
		SphereLight lamp;
		lamp.setColor(Color(1, 0.5, 0.25, 1));
		lamp.setIntensity(1);
		lamp.setRadius(0);
		lamp.setComputeShadows(false);
		lamp.setPosition(v3s(0, 4, 0));

		const Ray down(v3s(0, 1, 0), v3s(0, -1, 0));
		const auto lit = lamp.acummulationLight(down, hitAt(v3s(0, 0, 0), v3s(0, 1, 0)));
		if (lit.r() <= 0)
		{
			fail("sphere light with shadows off did not light a facing surface");
		}
	}

	{
		AreaLight lamp;
		lamp.setColor(Color(1, 1, 1, 1));
		lamp.setIntensity(1);
		lamp.setSamples(1);
		lamp.setComputeShadows(false);
		lamp.setMinX(0);
		lamp.setMaxX(0);
		lamp.setMinY(0);
		lamp.setMaxY(0);
		// The sample point is the transform origin. Put it above the surface.
		Matrix44 place = Matrix44::identity44;
		place.setOrigin(v3s(0, 2, 0));
		lamp.setTransform(place);

		const Ray down(v3s(0, 1, 0), v3s(0, -1, 0));
		const auto lit = lamp.acummulationLight(down, hitAt(v3s(0, 0, 0), v3s(0, 1, 0)));
		if (lit.r() <= 0)
		{
			fail("area light with shadows off did not light a facing surface");
		}
	}

	{
		Camera cam(v3s::zero, v3s::constZ, scalar(4.0), scalar(1.0), scalar(1.0));
		cam.setGlowSpread(scalar(0.08));
		const Ray primary(v3s(0, 0, 0), v3s(0, 0, 1));
		for (int i = 0; i < 24; i++)
		{
			const auto scattered = cam.glowRay(primary);
			const scalar align = primary.direction().unit().dot(scattered.direction().unit());
			if (align < std::cos(scalar(0.08)))
			{
				fail("lens glow ray scattered past glowSpread");
				break;
			}
		}
	}

	{
		const int side = 16;
		std::vector<float> color(static_cast<size_t>(side * side * 3), 0.35f);
		std::vector<float> albedo(static_cast<size_t>(side * side * 3), 0.7f);
		std::vector<float> normal(static_cast<size_t>(side * side * 3), 0.0f);
		for (int i = 0; i < side * side; ++i)
		{
			normal[static_cast<size_t>(i) * 3 + 1] = 1.0f;
		}
		std::string error;
		if (!denoiseFrame(color.data(), albedo.data(), normal.data(), side, side,
						  true, error))
		{
			fail(error.c_str());
		}
		else if (!(color[0] > 0.15f && color[0] < 0.6f))
		{
			fail("denoise moved a flat plate off its color");
		}
	}

	if (g_fails == 0)
	{
		std::cout << "  shaders: OK\n";
	}
	else
	{
		std::cout << "  shaders: FAILED (" << g_fails << ")\n";
	}
	return g_fails;
}
