#include "SkyDistribution.h"

#include "Color.h"
#include "CompensatedSum.h"
#include "Mis.h"

#include <algorithm>
#include <cmath>

using namespace vxCore;

SkyDistribution::SkyDistribution(const scalar *rgba, unsigned width, unsigned height,
								 scalar gamma, scalar gain, scalar intensity, scalar lightClamp)
	: m_width(width), m_height(height)
{
	if (!rgba || !width || !height || !(intensity > 0))
	{
		return;
	}

	// At most 4 MiB of double-precision masses, even for a 16K dome.
	// Accumulate every texel: a strided lookup can skip an entire highlight.
	m_stepX = 1 + (width - 1) / 1024;
	m_stepY = 1 + (height - 1) / 512;
	m_columns = 1 + (width - 1) / m_stepX;
	const unsigned rows = 1 + (height - 1) / m_stepY;
	m_cdf.assign(rows * m_columns + 1, 0);
	m_rowCos.resize(rows + 1);
	m_rowCos[0] = 1;
	const scalar dPhi = 2 * MU::PI / width;
	scalar top = 1;
	std::vector<CompensatedSum> masses(m_columns);
	CompensatedSum cumulative;
	for (unsigned y = 0; y < height; ++y)
	{
		const unsigned row = y / m_stepY;
		const scalar bottom = std::cos(MU::PI * (y + 1) / height);
		const scalar area = dPhi * (top - bottom);
		top = bottom;
		m_rowCos[row + 1] = bottom;
		for (unsigned x = 0; x < width; ++x, rgba += 4)
		{
			scalar r = rgba[0], g = rgba[1], b = rgba[2];
			if (gamma != 1)
			{
				Color c(r, g, b, 1);
				c.applyCurve(gamma, gain);
				r = c.r();
				g = c.g();
				b = c.b();
			}
			// Same peak-channel clamp as Dome::lightRadiance. Only the
			// sampling probabilities are reduced to luminance.
			const scalar peak = std::max({r, g, b});
			const scalar scale = lightClamp > 0 && peak * intensity > lightClamp
									 ? lightClamp / peak : intensity;
			const scalar lum = (0.2126 * r + 0.7152 * g + 0.0722 * b) * scale;
			if (lum > 0 && std::isfinite(lum))
			{
				masses[x / m_stepX].add(lum * area);
			}
		}
		if ((y + 1) % m_stepY == 0 || y + 1 == height)
		{
			for (unsigned col = 0; col < m_columns; ++col)
			{
				cumulative.add(masses[col].value());
				m_cdf[row * m_columns + col + 1] = cumulative.value();
				masses[col] = {};
			}
		}
	}
	const scalar total = cumulative.value();
	if (!(total > 0) || !std::isfinite(total))
	{
		m_cdf.clear();
		return;
	}
	for (auto &value : m_cdf)
	{
		value /= total;
	}
}

unsigned SkyDistribution::columnWidth(unsigned column) const
{
	return std::min(m_stepX, m_width - column * m_stepX);
}

v3s SkyDistribution::sample(const v3s &normal) const
{
	if (empty())
	{
		scalar pdf;
		return Mis::sampleUniformHemisphere(normal, pdf);
	}
	if (normal.length() == 0)
	{
		return v3s::zero;
	}

	const scalar u = MU::getRand();
	const auto upper = std::upper_bound(m_cdf.begin(), m_cdf.end(), u);
	const unsigned i = static_cast<unsigned>(upper - m_cdf.begin() - 1);
	const unsigned row = i / m_columns, column = i % m_columns;
	// Reuse the uniform residual within the selected CDF interval for
	// longitude. Uniform cos(theta) gives uniform solid angle in this cell.
	const scalar fraction = (u - m_cdf[i]) / (m_cdf[i + 1] - m_cdf[i]);
	const scalar x = column * m_stepX + fraction * columnWidth(column);
	const scalar phi = 2 * MU::PI * x / m_width - MU::PI;
	const scalar y = m_rowCos[row] + MU::getRand() * (m_rowCos[row + 1] - m_rowCos[row]);
	const scalar radius = std::sqrt(std::max(scalar(0), 1 - y * y));
	const v3s dir(radius * std::cos(phi), y, radius * std::sin(phi));
	return normal.dot(dir) < 0 ? dir.inverted() : dir;
}

scalar SkyDistribution::spherePdf(scalar u, scalar v) const
{
	const unsigned column = std::min(unsigned(u * m_width), m_width - 1) / m_stepX;
	const unsigned row = std::min(unsigned(v * m_height), m_height - 1) / m_stepY;
	const unsigned i = row * m_columns + column;
	const scalar area = (2 * MU::PI * columnWidth(column) / m_width) *
						(m_rowCos[row] - m_rowCos[row + 1]);
	return (m_cdf[i + 1] - m_cdf[i]) / area;
}

scalar SkyDistribution::pdf(const v3s &dir, const v3s &normal) const
{
	const scalar cosine = normal.dot(dir);
	if (empty())
	{
		return Mis::uniformHemispherePdf(cosine);
	}
	if (!(cosine > 0))
	{
		return 0;
	}
	// Either this direction or its antipode can be folded onto this ray.
	// The first row of the image is at +Y, as in Image::compute.
	const v2s uv = MU::normalToCartesian(dir);
	const scalar oppositeU = uv.x() < 0.5 ? uv.x() + 0.5 : uv.x() - 0.5;
	return spherePdf(uv.x(), 1 - uv.y()) + spherePdf(oppositeU, uv.y());
}
