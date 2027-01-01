#pragma once

#include "Color.h"

namespace vxCore
{
// Each ray tree samples a single wavelength. Indices are actual integer
// vacuum wavelengths in nanometres. A null selection preserves RGB mode.
struct SpectralPath
{
	unsigned nm;
	scalar probability, quartzIor, limoniteRate;
	Color basis, sensor;

	static const SpectralPath &at(unsigned nm);
	static const SpectralPath &draw(scalar uniform);
	static const SpectralPath *current() { return s_current; }

	// For contributions whose only source data are linear RGB. Linear in
	// the whole path contribution, including emission, indirect light and
	// volume terms, so projecting individual passes commutes with addition.
	Color project(const Color &radiance) const;

	class Scope
	{
		const SpectralPath *prior;
	public:
		explicit Scope(const SpectralPath &band) : prior(s_current) { s_current = &band; }
		~Scope() { s_current = prior; }
		Scope(const Scope &) = delete;
		Scope &operator=(const Scope &) = delete;
	};

private:
	static inline thread_local const SpectralPath *s_current = nullptr;
};
}
