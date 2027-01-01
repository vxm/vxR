#pragma once

#include "Color.h"
#include <array>

namespace vxCore
{
struct QuartzPhase;

// Physical distances are in world metres, even for scaled instances.
// These profiles replace the pigment and the free-flight controls together.
struct MineralOptics
{
	using RGB = std::array<scalar, 3>;
	RGB absorption, scattering; // inverse metres, full (not reduced) scattering
	const QuartzPhase *phase; // null for the isotropic, grey QS fit
	static const MineralOptics &veinQuartz();
	static const MineralOptics &quartzQS550();

	// A bed flight can be shortened by a chip, air pore or surface. Apply
	// the likelihood only after the geometry determines its actual length.
	scalar flight(const Color &weight) const;
	void apply(scalar distance, bool collision, v3s &dir, Color &weight) const;
	bool advance(scalar limit, scalar &distance, v3s &dir, Color &weight) const;
	Color guide() const;
};
}
