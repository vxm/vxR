#ifndef VXR_THERMAL_LAYER_H
#define VXR_THERMAL_LAYER_H

#include "Color.h"
#include <vector>

namespace vxCore
{
// A black core behind a cooler, emitting, absorbing grey layer.
// Only the angular profile changes. The material sets the RGB power.
class ThermalLayer
{
	scalar m_tau;
	Color m_ratio;
	std::vector<scalar> m_means;

	scalar transmission(scalar mu) const;
	scalar meanTransmission(scalar cosine) const;

public:
	ThermalLayer(scalar coreKelvin, scalar skinKelvin, scalar opticalDepth);
	Color apply(const Color &radiance, scalar mu, scalar normalCosine) const;
};
}
#endif
