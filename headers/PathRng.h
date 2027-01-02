#pragma once

#include <cstdint>

namespace vxCore
{

/// Path-addressed random numbers. Off by default: MathUtils keeps the
/// sequential mt19937 stream. When enabled, each draw is a hash of
/// (seed, pixel, sample, bounce, branch, walk, dimension), so a different
/// branch does not shift later draws. Thread count does not enter the key.
class PathRng
{
public:
	enum BranchId : unsigned
	{
		kRoot = 0,
		kCamera = 1,
		kGlow = 2,
		kLobes = 3,
		kDirect = 4,
		kSun = 5,
		kSky = 6,
		kMeshLight = 7,
		kReflect = 8,
		kRefract = 9,
		kSss = 10,
		kGi = 11,
		kGgx = 12,
		kCaustic = 13,
		kManifold = 14,
		kVolume = 15,
		kWalk = 16,
		kLight = 17,
		kWavelength = 18,
		kSandGuide = 19
	};

	static void setEnabled(bool enabled);
	static bool enabled();
	/// True while this thread is inside a path-mode sample.
	static bool active();

	static void beginSample(std::uint64_t seed, std::uint32_t pixel,
							std::uint32_t sample);
	static void endSample();
	static void setBounce(unsigned bounce);
	static unsigned bounce();
	static void setWalk(unsigned step);

	/// Uniform in [0, range). Advances the current branch dimension.
	static double next(double range = 1.0);

	// Give repeated estimates at the same bounce independent descendants.
	// The key survives inner Scope and setBounce calls, then unwinds.
	class ExitStream
	{
		std::uint64_t seed;
	public:
		explicit ExitStream(unsigned visit);
		~ExitStream();
		ExitStream(const ExitStream &) = delete;
		ExitStream &operator=(const ExitStream &) = delete;
	};

	/// Push an independent branch stream. Nested scopes restore the parent.
	class Scope
	{
	public:
		explicit Scope(unsigned branch);
		~Scope();
		Scope(const Scope &) = delete;
		Scope &operator=(const Scope &) = delete;

	private:
		bool m_live = false;
		unsigned m_branch = 0;
		unsigned m_dim = 0;
		unsigned m_walk = 0;
	};
};

} // namespace vxCore
