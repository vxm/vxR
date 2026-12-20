// One disposable scene per probe. See measure_grid_shadows.py for the driver.
#include "FileUtils.h"
#include "PerfStats.h"
#include "Scene.h"

#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace vxCore;

int main(int argc, char **argv)
try
{
	if (argc != 5)
		throw std::invalid_argument("expected scene, grid, width and height");
	std::string filename = argv[1];
	const int width = std::stoi(argv[3]), height = std::stoi(argv[4]);
	PerfStats::enable(false);
	PerfStats::setQuiet(true);
	FileUtils::path = FileUtils::removeLastFileOnRoute(filename);
	auto parser = std::make_shared<SceneParser>(filename);
	if (parser->procesScene() != VS::kSuccess)
		throw std::runtime_error("cannot parse scene");
	auto node = parser->getNodeByName(argv[2]);
	if (!node || node->type() != "vxGrid" || !node->active())
		throw std::invalid_argument(std::string("expected an active vxGrid named ") + argv[2]);

	MU::seedRand(271828, ~std::uint64_t(0));
	Scene scene(std::make_shared<ImageProperties>(width, height), "bvh");
	scene.build(parser);
	auto grid = std::static_pointer_cast<Grid>(node->node());
	if (!grid || !scene.camera() || !scene.dome() || !scene.dome()->hasSun())
		throw std::runtime_error("probe needs a built grid, a camera and a detectable HDR sun");
	const auto sun = scene.dome()->sunDirection();

	// Camera::ray takes row first. Preserve the mean pixel offset used by
	// Temporal.cpp when replacing stochastic jitter by a single 0.5 sample.
	auto camera = *scene.camera();
	const scalar rowShift = camera.pixelRadius() / (8 * width * std::tan(.5 * camera.horizontalAperture()));
	const scalar colShift = camera.pixelRadius() / (8 * height * std::tan(.5 * camera.verticalAperture()));
	camera.setLensSize(0);
	camera.setPixelRadius(0);
	Sampler sampler(1);
	long visible = 0, facing = 0, self = 0, external = 0, same = 0, near = 0;
	for (int y = 0; y < height; ++y)
		for (int x = 0; x < width; ++x)
		{
			const Ray ray = camera.ray({y / scalar(height) + rowShift,
										x / scalar(width) + colShift}, sampler);
			scalar t0, t1;
			if (!grid->bounds().intersect(RayInv(ray), t0, t1))
				continue;
			Collision hit;
			if (!scene.throwRay(ray, hit) || hit.m_geo != grid.get())
				continue;
			++visible;
			if (hit.normal().dot(sun) <= 0)
				continue;
			++facing;
			Collision blocker;
			const Ray shadow(hit.position() + hit.normal() * 1.e-9, sun, VisionType::kOpaque);
			if (!scene.throwRay(shadow, blocker))
				continue;
			if (blocker.m_geo != grid.get())
				++external;
			else if (blocker.m_primitiveId == hit.m_primitiveId)
				++same;
			else
			{
				++self;
				if ((blocker.position() - hit.position()).length() < 1.e-6)
					++near;
			}
		}

	const long n = grid->resolution(), active = grid->numActiveVoxels();
	long bottom = 0;
	for (long z = 0; z < n; ++z)
		for (long x = 0; x < n; ++x)
			bottom += grid->active(x, 0, z);
	// Destructive six-neighbour flood fill, only after every ray is traced.
	grid->keepGrounded();
	std::cout << "\nGRID_SHADOWS {\"resolution\":" << n
			  << ",\"active\":" << active << ",\"bottom\":" << bottom
			  << ",\"grounded\":" << grid->numActiveVoxels()
			  << ",\"visible\":" << visible << ",\"sun_facing\":" << facing
			  << ",\"self_shadowed\":" << self << ",\"external\":" << external
			  << ",\"same_cell\":" << same << ",\"near\":" << near << "}\n";
	return 0;
}
catch (const std::exception &e)
{
	std::cerr << e.what() << '\n';
	return 1;
}
