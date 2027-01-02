#pragma once

#include "Color.h"
#include <cstdint>
#include <string>
#include <vector>

namespace vxCore
{
// An absorbing layer in the outer part of a quartz grain. The bed still
// supplies the interfaces, host absorption and scattering free flights.
struct SandStain
{
	scalar fraction; // fraction of quartz grains carrying a stain
	scalar relativeThickness; // thickness / nominal diameter
	scalar loading; // equivalent solid pigment distance / layer distance

	static const SandStain &limonite();
	static scalar absorption(scalar nm); // inverse metres
	static Color transmission(scalar pigmentMetres);

	bool coated(const v3s &site, std::uint32_t seed) const;
	// Origin relative to the grain centre, unit direction, and length
	// already clipped to the nearest scatter, surface, chip or contact.
	scalar shellLength(const v3s &origin, const v3s &dir, scalar length, scalar radius) const;
};

// Fraction of coated sites in world XZ. All depths and both directions
// through a grain use one coating decision. The field is read once at load.
class SandStainMap
{
	v2s origin, size;
	size_t nx{}, nz{};
	std::vector<scalar> fractions;
public:
	SandStainMap(const std::string &path, v2s origin, v2s size);
	scalar fractionAt(const v3s &centre, scalar fallback) const;
};
}
