#pragma once

#include "Color.h"
#include <array>

namespace vxCore
{
// Randomly oriented quartz host and equivalent spherical fluid inclusions.
// The optical constants and line intercepts are inputs. The angular response
// and single-inclusion scattering efficiency are predictions of Mie theory.
struct QuartzPhase
{
	// Herbin et al. (2023), crystalline quartz S1, sampled in RGB order.
	static constexpr std::array<scalar, 3> wavenumber{16100, 18200, 21700}; // cm^-1
	static constexpr scalar hostIor = 1.542;
	// Kinnunen (1989), Table 2, vein quartz specimen 3.
	static constexpr scalar chord = 3.13e-6; // mean inclusion intercept, m
	static constexpr scalar fraction = .00917; // volume fraction

	static constexpr unsigned bins = 16384;
	struct Band
	{
		scalar efficiency, meanCosine;
		std::array<scalar, bins + 1> cdf;
	};
	std::array<Band, 3> bands;
	// Uniform steps in angle resolve the narrow forward peak. Within a
	// bin, interpolate in cosine to sample uniformly in solid angle.
	static const std::array<scalar, bins + 1> &grid();
	const std::array<scalar, bins + 1> &cosine = grid();
	static const QuartzPhase &get();
	// A single inclusion phase at the requested vacuum wavenumber in
	// inverse centimetres and dispersive refractive index of the host.
	static void tabulate(Band &band, scalar waveNumber, scalar host);

private:
	QuartzPhase();
};
}
