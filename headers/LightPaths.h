#pragma once

#include "CompensatedSum.h"
#include <array>
#include <string>
#include <vector>

namespace vxCompute { class StillCheckpoint; }
namespace vxCore
{
// Disjoint camera-side events. Engraving is the portion of the first
// dielectric traversal reflected by an internal gap, excluded from Transmission.
enum class LightPath : unsigned
{
	Diffuse, Specular, Transmission, Engraving, Subsurface, Emission, Volume, Count
};
constexpr unsigned pathCount = static_cast<unsigned>(LightPath::Count);
constexpr unsigned indexOf(LightPath path) { return static_cast<unsigned>(path); }
inline constexpr std::array<const char *, pathCount> pathNames{
	"diffuse", "specular", "transmission", "engraving", "subsurface", "emission", "volume"
};

struct ProjectedLobes
{
	Color diffuse, specular;
};

using PathSums = std::array<RadianceSum, pathCount>;

// Only lives on the stack of the worker owning a camera sample. Each split
// branch gets its own throughput but accumulates into the same sample.
struct CameraPaths
{
	PathSums &sample;
	Color throughput;

	void add(LightPath path, const Color &value) const
	{
		sample[indexOf(path)].add(throughput * value);
	}
	void surface(const ProjectedLobes &lobes, const Color &incident) const
	{
		add(LightPath::Diffuse, incident * lobes.diffuse);
		add(LightPath::Specular, incident * lobes.specular);
	}
};

struct PathPixel
{
	PathSums sums;
	std::array<CompensatedSum, pathCount> squares;
	void add(const PathSums &sample, scalar weight);
};

class LightPathFilm
{
	friend class vxCompute::StillCheckpoint;
	std::array<std::vector<Color>, pathCount> m_layers;
	std::array<std::vector<scalar>, pathCount> m_confidence;
	std::vector<Color> m_output;

public:
	void reset(size_t pixels, bool filter);
	void store(size_t pixel, const PathPixel &data, unsigned cap, unsigned samples);
	bool writePlane(const std::string &file, unsigned layer, unsigned width, unsigned height) const;
	bool reconstruct(int width, int height, float *albedo, float *normal, bool cleanAux, unsigned threads);
	const std::vector<Color> &output() const { return m_output; }
};
}
