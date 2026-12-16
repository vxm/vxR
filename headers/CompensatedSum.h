#ifndef VXCOMPENSATEDSUM_H
#define VXCOMPENSATEDSUM_H

#include "Color.h"
#include <cmath>

namespace vxCore
{

/// Neumaier summation retains small contributions next to a bright sample,
/// even when the next term is larger than the running sum.
class CompensatedSum
{
	scalar m_sum = 0;
	scalar m_correction = 0;

public:
	void add(scalar x)
	{
		const scalar next = m_sum + x;
		m_correction += std::abs(m_sum) >= std::abs(x) ? (m_sum - next) + x
													   : (x - next) + m_sum;
		m_sum = next;
	}

	scalar value() const { return m_sum + m_correction; }
};

/// Light contributions carry RGB radiance. Opacity belongs to the surface.
class RadianceSum
{
	CompensatedSum m_r, m_g, m_b;

public:
	void add(const Color &c)
	{
		m_r.add(c.r());
		m_g.add(c.g());
		m_b.add(c.b());
	}

	Color value() const { return {m_r.value(), m_g.value(), m_b.value(), 1}; }
	Color mean(unsigned count) const
	{
		return {m_r.value() / count, m_g.value() / count, m_b.value() / count, 1};
	}
};

} // namespace vxCore
#endif
