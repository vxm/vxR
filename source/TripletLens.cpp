#include "TripletLens.h"
#include "Ggx.h"
#include "MathUtils.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace vxCore
{
scalar TripletLens::Surface::sag(scalar radius) const
{
	// Height relative to the vertex, avoiding cancellation for near-flat faces.
	const scalar x = curvature*radius;
	return x*radius/(1+std::sqrt(1-x*x));
}

std::vector<TripletLens::Surface> TripletLens::readSurfaces(const std::string &file)
{
	if (file.empty())
		return {{0, 1/14.02, 1.55, 7.8}, {3, 1/368.45, 1, 7.8}, {5, -1/34.56, 1.79, 7.8},
				{6.3, 1/20.57, 1, 7.8}, {8.3, 1/80.39, 1.60, 7.8}, {11.3, -1/17.74, 1, 7.8}};

	std::ifstream in(file);
	if (!in) throw std::invalid_argument("Cannot open lens file " + file);
	std::vector<Surface> surfaces;
	std::string line;
	unsigned number = 0;
	auto invalid = [&](const char *reason) {
		throw std::invalid_argument(file + ":" + std::to_string(number) + ": " + reason);
	};
	while (std::getline(in, line))
	{
		++number;
		std::istringstream row(line.substr(0, line.find('#')));
		row.imbue(std::locale::classic());
		if ((row >> std::ws).eof()) continue;
		scalar z, radius, index, diameter;
		if (!(row >> z >> radius >> index >> diameter) || !(row >> std::ws).eof())
			invalid("expected vertex Z, signed radius, index after surface and clear diameter");
		if (!(std::isfinite(z) && z >= 0 && std::isfinite(radius) && std::isfinite(index) &&
			  index >= 1 && std::isfinite(diameter) && diameter > 0 &&
			  (radius == 0 || std::abs(radius) > diameter/2)))
			invalid("invalid spherical surface");
		const Surface next{z, radius == 0 ? 0 : 1/radius, index, diameter/2};
		if (surfaces.empty())
		{
			if (z+next.sag(next.clearRadius) < 0) invalid("surface crosses the rear stop");
		}
		else
		{
			// Two coaxial spherical caps have a monotonic separation over
			// their common pupil. Check the axis and outermost shared radius.
			const auto &prev = surfaces.back();
			const scalar r = std::min(prev.clearRadius, next.clearRadius);
			if (!(z > prev.z && z+next.sag(r) > prev.z+prev.sag(r)))
				invalid("lens surfaces touch or intersect");
		}
		surfaces.push_back(next);
	}
	if (in.bad() || surfaces.size() < 2 || surfaces.back().index != 1)
		invalid("expected at least two surfaces ending in air");
	return surfaces;
}

TripletLens::TripletLens(const Settings &s, scalar focusDistance) :
	m_settings(s), m_surfaces(readSurfaces(s.lensFile))
{
	auto positive = [](scalar x) { return std::isfinite(x) && x > 0; };
	if (!positive(s.mmPerUnit) || !positive(s.sensorWidth) || !positive(s.stopDiameter) ||
		(s.stopZ == 0 && s.stopDiameter > 2*m_surfaces.front().clearRadius) ||
		!positive(s.exposure) || !std::isfinite(s.rotation) ||
		!(s.bladeCurvature >= 0 && s.bladeCurvature <= 1) ||
		(s.blades && (s.blades < 3 || s.blades > 64)))
		throw std::invalid_argument("Invalid lens dimensions, aperture or exposure");
	if (s.stopZ != 0)
	{
		// Include the full clear caps. A blade cannot intrude into the glass
		// even if the on-axis spacing of the two vertices looks sufficient.
		for (size_t i = 1; i < m_surfaces.size(); ++i)
		{
			const auto &left = m_surfaces[i-1], &right = m_surfaces[i];
			if (left.index == 1 && left.z + std::max(0., left.sag(left.clearRadius)) < s.stopZ &&
				s.stopZ < right.z + std::min(0., right.sag(right.clearRadius)))
				m_irisAfter = i;
		}
		if (!m_irisAfter) throw std::invalid_argument("stopZMM must lie in an unobstructed air gap");
		const auto &rear = m_surfaces.front();
		m_rearMaxZ = rear.z + std::max(0., rear.sag(rear.clearRadius));
	}
	else if (s.fullPupil)
		throw std::invalid_argument("Full pupil sampling requires an internal stop");
	if (s.bladeCurvature == 1) m_settings.blades = 0;
	const auto blades = m_settings.blades;
	const scalar r = s.stopDiameter/2;
	m_area = r*r*(blades ? blades*.5*std::sin(2*MU::PI/blades) : MU::PI);
	m_rotation = std::remainder(s.rotation, 360.) * MU::PI / 180;
	if (blades)
	{
		const scalar k = s.bladeCurvature, h = MU::PI/blades, c = std::cos(h);
		m_cosHalfBlade = c;
		m_sin2 = std::sin(h)*std::sin(h);
		// Each arc passes through the two blade vertices, with radius r/k.
		// Rationalize its centre offset to retain precision near k = 1.
		m_arcOffset = c*(1-k)*(1+k)/(std::sqrt(1-k*k*m_sin2)+k*c);
	}
	refocus(focusDistance);
}

void TripletLens::refocus(scalar focusDistance)
{
	// Transfer (height, n*slope) from the rear vertex to the focus plane.
	// A point on the film focuses when the ray height at the target does
	// not depend on pupil position, i.e. A + B/sensorDistance = 0.
	const scalar focus = focusDistance*m_settings.mmPerUnit;
	scalar a = 1, b = 0, c = 0, d = 1, n = 1, z = 0;
	scalar irisA = 0, irisB = 0;
	for (const auto &s : m_surfaces)
	{
		if (m_irisAfter && &s == &m_surfaces[m_irisAfter])
		{
			const scalar air = m_settings.stopZ - z;
			irisA = a + air*c;
			irisB = b + air*d;
		}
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
	if (!(focus > z && a < 0 && c < 0 && distance > 0 && std::isfinite(distance) &&
		  std::isfinite(-1/c) && std::isfinite(-focus/a)))
		throw std::invalid_argument("Lens cannot focus at this distance");
	m_distance = distance;
	m_efl = -1/c;
	m_fieldScale = -focus/a;
	if (m_irisAfter)
	{
		// h_iris = A h_rear + B (h_rear - h_film)/distance.
		const scalar factor = irisA + irisB/distance;
		m_pupilScale = factor == 0 ? 0 : 1/std::abs(factor);
		m_pupilShift = factor == 0 ? 0 : (irisB/distance)/factor;
	}
}

TripletLens::StopSample TripletLens::sampleStop(scalar u, scalar v) const
{
	const unsigned blades = m_settings.blades;
	const scalar radius = .5*m_settings.stopDiameter*std::sqrt(v);
	const auto rim = [radius](scalar a) { return v3s(radius*std::cos(a), radius*std::sin(a), 0); };
	if (!blades) return {rim(2*MU::PI*u), m_area};
	// Equal-area triangles. Reuse the residual of the blade draw.
	const scalar i = std::floor(u*blades), t = u*blades-i;
	const scalar step = 2*MU::PI/blades, a = m_rotation+i*step;
	const auto chord = rim(a)*(1-t) + rim(a+step)*t;
	const scalar k = m_settings.bladeCurvature;
	if (k == 0) return {chord, m_area};
	// Stretch the chord out to the circular edge along the same azimuth.
	// The positive root of k*b*s² + 2*d*s = k+2*d is well-conditioned
	// in this form even for nearly straight blades. A radial scaling by
	// s(angle) has area Jacobian s², including for off-axis samples.
	const scalar b = 1-4*t*(1-t)*m_sin2, d = m_arcOffset;
	const scalar scale = (k+2*d)/(d+std::sqrt(d*d+k*b*(k+2*d)));
	return {chord*scale, m_area*scale*scale};
}

bool TripletLens::insideStop(const v3s &p) const
{
	const scalar r = m_settings.stopDiameter/2;
	const scalar r2 = p.x()*p.x() + p.y()*p.y();
	if (!(r2 <= r*r)) return false;
	if (!m_settings.blades || r2 <= r*r*m_cosHalfBlade*m_cosHalfBlade) return true;
	// The nearest blade normal gives the tightest constraint. The same
	// circle as sampleStop, written without division by the curvature.
	const scalar step = 2*MU::PI/m_settings.blades;
	const scalar angle = std::atan2(p.y(), p.x()) - m_rotation - .5*step;
	const scalar projection = std::sqrt(r2)*std::cos(std::remainder(angle, step));
	return m_settings.bladeCurvature*(r2-r*r) +
		   2*m_arcOffset*r*(projection/m_cosHalfBlade-r) <= 0;
}

TripletLens::StopSample TripletLens::samplePupil(scalar x, scalar y, scalar u, scalar v) const
{
	// Every valid point on the first face projects to the rear plane as a
	// convex combination of that point and the film position. Enclose all
	// projections, including those outside the paraxial pupil due to sag.
	const scalar rear = m_surfaces.front().clearRadius;
	const scalar full = rear + std::max(0., std::hypot(x,y)-rear)*m_rearMaxZ/(m_distance+m_rearMaxZ);
	const scalar guide = .56*m_settings.stopDiameter*m_pupilScale;
	const v3s centre(x*m_pupilShift, y*m_pupilShift, 0);
	// Mix a padded first-order disk with an unrestricted sample. The padding
	// affects only variance. Evaluate the density of BOTH disks wherever
	// they overlap. Blocked rays stay in the average with zero weight.
	const scalar mix = !m_settings.fullPupil && guide > 0 && guide < full &&
		std::isfinite(centre.x()) && std::isfinite(centre.y()) ? .9 : 0;
	const bool guided = u < mix;
	const scalar angle = 2*MU::PI*(guided ? u/mix : (u-mix)/(1-mix));
	const scalar radius = std::sqrt(v)*(guided ? guide : full);
	const v3s offset(radius*std::cos(angle), radius*std::sin(angle), 0);
	const auto p = guided ? centre+offset : offset;
	if (p.dot(p) > full*full) return {p, 0};
	scalar pdf = (1-mix)/(full*full);
	if (mix && (p-centre).dot(p-centre) <= guide*guide) pdf += mix/(guide*guide);
	return {p, MU::PI/pdf};
}

TripletLens::Sample TripletLens::trace(scalar filmX, scalar filmY, scalar u, scalar v) const
{
	const auto stop = m_irisAfter ? samplePupil(filmX, filmY, u, v) : sampleStop(u, v);
	if (!stop.inversePdf) return {};
	auto p = stop.point;
	auto dir = (p-v3s(filmX,filmY,-m_distance)).unit();
	// Projected solid angle of the sampled pupil times the sensor cosine.
	const scalar cos2 = dir.z()*dir.z();
	scalar weight = m_settings.exposure*stop.inversePdf*cos2*cos2/(m_distance*m_distance);
	scalar n = 1;
	for (const auto &s : m_surfaces)
	{
		if (m_irisAfter && &s == &m_surfaces[m_irisAfter])
		{
			if (!(dir.z() > 0)) return {};
			const auto hit = p + dir*((m_settings.stopZ-p.z())/dir.z());
			if (!insideStop(hit)) return {};
		}
		const auto q = p-v3s(0,0,s.z);
		const scalar k = s.curvature;
		// k |q+t d|^2 = 2 (q.z + t d.z). The incident-facing root
		// is (b - sqrt(det))/k. Rationalize it for long radii and
		// planes. In thick glass the ray can start behind the centre
		// of a negative-radius face, where b < 0 and the direct form
		// avoids cancellation instead.
		const scalar b = dir.z()-k*q.dot(dir), c = k*q.dot(q)-2*q.z();
		const scalar det = b*b-k*c;
		if (!(det > 0) || !std::isfinite(det) || (k == 0 && b <= 0)) return {};
		const scalar root = std::sqrt(det);
		const scalar t = b >= 0 ? c/(b+root) : (b-root)/k;
		if (!(t >= 0) || !std::isfinite(t)) return {};
		p = p+dir*t;
		// Only the cap containing the prescribed vertex is physical.
		if (!(1-k*(p.z()-s.z) > 0 && p.x()*p.x()+p.y()*p.y() <= s.clearRadius*s.clearRadius)) return {};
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
