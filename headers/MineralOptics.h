#pragma once

#include "Color.h"
#include "QuartzPhase.h"
#include <array>

namespace vxCore
{
// Physical distances are in world metres, even for scaled instances.
// These profiles replace the pigment and the free-flight controls together.
struct MineralOptics
{
	using RGB = std::array<scalar, 3>;
	RGB absorption, scattering; // inverse metres, full (not reduced) scattering
	const QuartzPhase *phase = nullptr; // three-channel mixture for the RGB walk
	const QuartzPhase::Band *monochrome = nullptr; // both null for isotropic sand
	static const MineralOptics &veinQuartz();
	static const MineralOptics &quartzQS550();
	// Integer vacuum wavelengths in [380,780] nm. The spectral profile
	// multiplies all components by the same monochromatic throughput.
	static scalar quartzIor(unsigned nm);
	static const MineralOptics &spectralQuartz(unsigned nm);
	static const MineralOptics &spectralSand(unsigned nm);
	scalar meanCosine(unsigned channel) const;

	// A bed flight can be shortened by a chip, air pore or surface. Apply
	// the likelihood only after the geometry determines its actual length.
	scalar flight(const Color &weight) const;
	void apply(scalar distance, bool collision, v3s &dir, Color &weight) const;
	bool advance(scalar limit, scalar &distance, v3s &dir, Color &weight) const;
	Color guide() const;
};
}
