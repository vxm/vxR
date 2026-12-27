#include "TripletLens.h"
#include "Ggx.h"
#include "MathUtils.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace vxCore
{
namespace
{
// Positive radius means the centre is towards the subject. Each row gives
// the axial vertex, curvature and index of the medium after transmission.
struct Surface { scalar z, curvature, index; };
constexpr Surface prescription[] = {
	{0, 1/14.02, 1.55}, {3, 1/368.45, 1}, {5, -1/34.56, 1.79},
	{6.3, 1/20.57, 1}, {8.3, 1/80.39, 1.60}, {11.3, -1/17.74, 1}
};
constexpr scalar clearRadius = 7.8;
}

TripletLens::TripletLens(const Settings &s, scalar focusDistance) : m_settings(s)
{
	auto positive = [](scalar x) { return std::isfinite(x) && x > 0; };
	if (!positive(s.mmPerUnit) || !positive(s.sensorWidth) || !positive(s.stopDiameter) ||
		s.stopDiameter > 2*clearRadius || !positive(s.exposure) || !std::isfinite(s.rotation) ||
		(s.blades && (s.blades < 3 || s.blades > 64)))
		throw std::invalid_argument("Invalid triplet dimensions, aperture or exposure");
	const scalar r = s.stopDiameter/2;
	m_area = r*r*(s.blades ? s.blades*.5*std::sin(2*MU::PI/s.blades) : MU::PI);
	m_rotation = std::remainder(s.rotation, 360.) * MU::PI / 180;
	refocus(focusDistance);
}

void TripletLens::refocus(scalar focusDistance)
{
	// Transfer (height, n*slope) from the rear vertex to the focus plane.
	// A point on the film focuses when the ray height at the target does
	// not depend on pupil position, i.e. A + B/sensorDistance = 0.
	const scalar focus = focusDistance*m_settings.mmPerUnit;
	scalar a = 1, b = 0, c = 0, d = 1, n = 1, z = 0;
	for (const auto &s : prescription)
	{
		const scalar shift = (s.z-z)/n;
		a += shift*c;
		b += shift*d;
		const scalar power = (s.index-n)*s.curvature;
		c -= power*a;
		d -= power*b;
		n = s.index;
		z = s.z;
	}
	a += (focus-z)*c;
	b += (focus-z)*d;
	const scalar distance = -b/a;
	if (!(focus > z && a < 0 && distance > 0 && std::isfinite(distance)))
		throw std::invalid_argument("Triplet cannot focus at this distance");
	m_distance = distance;
	m_efl = -1/c;
	m_fieldScale = -focus/a;
}

TripletLens::Sample TripletLens::trace(scalar filmX, scalar filmY, scalar u, scalar v) const
{
	const unsigned blades = m_settings.blades;
	const scalar radius = .5*m_settings.stopDiameter*std::sqrt(v);
	const auto rim = [radius](scalar a) { return v3s(radius*std::cos(a), radius*std::sin(a), 0); };
	v3s p;
	if (blades)
	{
		// Equal-area triangles. Reuse the residual of the blade draw.
		const scalar i = std::floor(u*blades), t = u*blades-i;
		const scalar step = 2*MU::PI/blades, a = m_rotation+i*step;
		p = rim(a)*(1-t) + rim(a+step)*t;
	}
	else p = rim(2*MU::PI*u);
	auto dir = (p-v3s(filmX,filmY,-m_distance)).unit();
	// Projected solid angle of the sampled pupil times the sensor cosine.
	const scalar cos2 = dir.z()*dir.z();
	scalar weight = m_settings.exposure*m_area*cos2*cos2/(m_distance*m_distance);
	scalar n = 1;
	for (const auto &s : prescription)
	{
		const auto q = p-v3s(0,0,s.z);
		const scalar k = s.curvature;
		// k |q+t d|^2 = 2 (q.z + t d.z). Rationalize the vertex-side
		// root so the long-radius surfaces retain their small sag.
		const scalar b = dir.z()-k*q.dot(dir), c = k*q.dot(q)-2*q.z();
		const scalar det = b*b-k*c;
		if (!(b > 0 && det > 0)) return {};
		const scalar t = c/(b+std::sqrt(det));
		if (!(t >= 0)) return {};
		p = p+dir*t;
		if (p.x()*p.x()+p.y()*p.y() > clearRadius*clearRadius) return {};
		const auto normal = (v3s::constZ-(p-v3s(0,0,s.z))*k).unit();
		const scalar ci = std::min(1., normal.dot(dir)), eta = n/s.index;
		if (!(ci > 0)) return {};
		scalar ct;
		const scalar reflectance = GgxBrdf::dielectricFresnel(ci, eta, ct);
		if (!(ct > 0)) return {};
		// The radiance index ratios telescope because both ends are air.
		weight *= 1-reflectance;
		dir = (dir*eta+normal*(ct-eta*ci)).unit();
		n = s.index;
	}
	if (!(dir.z() > 0)) return {};
	return {p, dir, weight};
}
}
