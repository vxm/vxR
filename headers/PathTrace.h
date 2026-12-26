#pragma once

#include "Collision.h"
#include <cstdint>
#include <string>

namespace vxCore
{
class Scene;
}

namespace vxCompute
{

/// Compact per-sample path fingerprints. Off unless --path-trace is set.
class PathTrace
{
public:
	enum Kind : std::uint8_t
	{
		kHit = 0,
		kMiss = 1,
		kLobe = 2,
		kVis = 3,
		kGgx = 4,
		kSss = 5,
		kVolume = 6
	};

	enum Lobe : std::uint16_t
	{
		kDiffuse = 1,
		kReflect = 2,
		kRefract = 4,
		kSubsurface = 8,
		kGi = 16,
		kSplit = 32,
		kGgxShader = 64
	};

	enum Vis : std::uint16_t
	{
		kSun = 0,
		kSky = 1,
		kMesh = 2,
		kLight = 3,
		kBlocked = 256
	};

	static void configure(const std::string &directory, int frame,
						  unsigned rectX, unsigned rectY, unsigned rectW,
						  unsigned rectH, bool fullRect);
	static bool enabled();
	static void beginFrame(unsigned width, unsigned height, unsigned samples,
						   std::uint64_t seed, bool pathRng);
	static void beginSample(unsigned pixel, unsigned sample);
	static void endSample();
	static bool writeFrame();

	static void hit(const vxCore::Scene &scene, const vxCore::Collision &col);
	static void miss();
	static void lobes(std::uint16_t flags);
	static void visibility(std::uint16_t strategy, bool blocked);
	static void ggx(bool specular);
	static void sss(unsigned step, bool scatter);
	static void volume(bool scattered);

	static std::uint32_t draws();
	static void countDraw();
};

} // namespace vxCompute
