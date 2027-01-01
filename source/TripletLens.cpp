#include "TripletLens.h"
#include "Ggx.h"
#include "MathUtils.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace vxCore
{
namespace
{
// SCHOTT glass catalogue, wavelengths in micrometres. See data/lenses/README.md.
enum Glass { Air, BK7, SK16, SF6 };
constexpr scalar dLine = 587.5618;
std::array<scalar,4> indices(scalar nm)
{
	const auto x = nm*nm*1e-6;
	return {1,
		std::sqrt(1 + 1.03961212*x/(x-.00600069867) + .231792344*x/(x-.0200179144) + 1.01046945*x/(x-103.560653)),
		std::sqrt(1 + 1.34317774*x/(x-.00704687339) + .241144399*x/(x-.0229005) + .994317969*x/(x-92.7508526)),
		std::sqrt(1 + 1.77931763*x/(x-.0133714182) + .338149866*x/(x-.0617533621) + 2.08734474*x/(x-174.01759))};
}

// Imaginary refractive index k, SCHOTT optical glass catalog 2017-01-20b
// via RefractiveIndex.INFO (CC0). Bracket the full 380–780 nm band.
struct Extinction { scalar nm, k[3]; };
constexpr Extinction table[] = {
	// nm      N-BK7        N-SK16       N-SF6
	{380,  {2.0740e-08, 8.7780e-08, 2.2166e-06}},
	{390,  {1.3731e-08, 5.5860e-08, 1.1068e-06}},
	{400,  {1.0227e-08, 3.8782e-08, 6.2936e-07}},
	{405,  {9.0558e-09, 3.3961e-08, 4.9718e-07}},
	{420,  {9.3912e-09, 2.8374e-08, 2.8171e-07}},
	{436,  {1.1147e-08, 2.6623e-08, 1.9327e-07}},
	{460,  {1.0286e-08, 2.3617e-08, 1.4616e-07}},
	{500,  {9.5781e-09, 1.4389e-08, 9.3406e-08}},
	{546,  {6.9658e-09, 1.0459e-08, 4.9357e-08}},
	{580,  {9.2541e-09, 1.1111e-08, 3.7298e-08}},
	{620,  {1.1877e-08, 1.3863e-08, 4.3902e-08}},
	{660,  {1.2643e-08, 1.2643e-08, 5.1035e-08}},
	{700,  {8.9305e-09, 8.9305e-09, 3.8205e-08}},
	{1060, {1.0137e-08, 1.6913e-08, 1.3523e-08}}
};

std::array<scalar,4> absorption(scalar nm)
{
	const auto *b = std::lower_bound(std::begin(table)+1, std::end(table), nm,
									  [](const Extinction &row, scalar v) { return row.nm < v; });
	const auto &a = b[-1];
	const auto t = (nm-a.nm)/(b->nm-a.nm);
	std::array<scalar,4> result{};
	for (size_t i = 0; i < 3; ++i)
		result[i+1] = (4*MU::PI*1e6/nm)*(a.k[i]+t*(b->k[i]-a.k[i])); // mm⁻¹
	return result;
}
}

void TripletLens::specialtySurfaces()
{
	const auto &opt = m_settings;
	const bool split = opt.specialty == "splitDiopter";
	if (!split && (opt.splitOffset != 0 || opt.splitPower != 1 || opt.splitRotation != 0))
		throw std::invalid_argument("Split settings require a splitDiopter");
	if (opt.specialty.empty())
	{
		if (opt.ghosts) throw std::invalid_argument("Ghosts require a specialty lens");
		m_surfaces = readSurfaces(opt.lensFile);
		return;
	}
	if (!opt.lensFile.empty() || opt.stopZ != 0)
		throw std::invalid_argument("Specialty lenses use a built-in prescription and rear stop");
	const auto glass = indices(dLine);
	auto add = [&](scalar z, scalar radius, Glass medium, scalar clear, bool cylinder = false) {
		m_surfaces.push_back({z, radius == 0 ? 0 : 1/radius, glass[medium], clear, medium, cylinder});
	};
	if (opt.specialty == "probe")
	{
		// Four cemented relay doublets. Two inversions preserve image parity.
		auto relay = [&](scalar z) {
			add(z, 35.083789577039, SK16, 7.4);
			add(z + 4.8, -8.969530357484, SF6, 7.4);
			add(z + 6.3, -18.569992442240, Air, 7.4);
			add(z + 61.75937647016, 18.569992442240, SF6, 7.4);
			add(z + 63.25937647016, 8.969530357484, SK16, 7.4);
			add(z + 68.05937647016, -35.083789577039, Air, 7.4);
		};
		relay(0);
		relay(104.79062229006);
		// Field lens and short-focus objective near the tip.
		add(187.92793084129, 9.669462287543, SK16, 4);
		add(190.92793084129, -90.789909868561, Air, 4);
		add(197.78860312241, -2.920439132622, SF6, 2.1);
		add(202.41059935600, -3.854721345095, Air, 2.1);
		add(205.69248038347, 8.511156823353, SF6, 2.1);
		add(210.85670836091, 7.079171094122, Air, 2.1);
		add(211.31073726059, -86.446202914495, SK16, 2.3);
		add(214.01957282504, 73.260480630664, Air, 2.3);
		add(214.96595577411, -3.705134605527, BK7, 3.3);
		add(215.16589014051, -29.191320867029, Air, 3.3);
		return;
	}
	// Taking lens shared by the two attachments. Original dispersive
	// four-element design, optimized for a 24 mm gate and 3 mm rear stop.
	add(0, 19.818177854349, SF6, 4);
	add(3.25146421759, -105.450729019038, Air, 4);
	add(3.93466515429, -14.587959606209, SF6, 5);
	add(4.71752519358, 30.972630153791, Air, 5);
	add(5.95003259092, -20.270860819659, SK16, 7);
	add(10.45954582224, -10.495394603207, Air, 7);
	add(11.10948716717, 32.943539893680, BK7, 8);
	add(22.90323483335, 97.580678532439, Air, 8);
	if (split)
	{
		if (!(opt.splitPower > 0 && opt.splitPower <= 10 && std::abs(opt.splitOffset) < 13 &&
			  std::isfinite(opt.splitRotation)))
			throw std::invalid_argument("Split diopter needs power in (0,10] D, |offset| < 13 mm and finite rotation");
		const auto a = std::remainder(opt.splitRotation, 360.)*MU::PI/180;
		m_cutNormal = {std::cos(a), std::sin(a), 0};
		// A plano-convex element in air has power (n-1)/|R|, in m⁻¹.
		add(25, 0, BK7, 13);
		add(27.5, -1000*(glass[BK7]-1)/opt.splitPower, Air, 13);
	}
	else if (opt.specialty == "anamorphic")
	{
		// Cylindrical cemented doublets, axes parallel to sensor Y.
		add(27.27797096428, 37.390039758792, SK16, 11, true);
		add(30.75015977467, -84.231137010792, SF6, 11, true);
		add(41.00413101372, 11803.456272875876, Air, 11, true);
		add(49.79796110345, -97.506775157048, SF6, 16, true);
		add(52.12573314233, -40.442599223924, SK16, 16, true);
		add(52.92568303567, 36.921520560722, Air, 16, true);
	}
	else throw std::invalid_argument("Unknown specialty lens");
}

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
	m_settings(s)
{
	specialtySurfaces();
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
	const bool split = m_settings.specialty == "splitDiopter";
	const bool anamorphic = m_settings.specialty == "anamorphic";
	for (const auto &s : m_surfaces)
	{
		// Set film distance with the clear half of the split diopter.
		if (split && &s == &m_surfaces[m_surfaces.size()-2]) break;
		if (m_irisAfter && &s == &m_surfaces[m_irisAfter])
		{
			const scalar air = m_settings.stopZ - z;
			irisA = a + air*c;
			irisB = b + air*d;
		}
		const scalar shift = (s.z-z)/n;
		a += shift*c;
		b += shift*d;
		// The vertical meridian sees the cylinders as plane slabs.
		const scalar power = s.cylinder ? 0 : (s.index-n)*s.curvature;
		c -= power*a;
		d -= power*b;
		n = s.index;
		z = s.z;
	}
	a += (focus-z)*c;
	b += (focus-z)*d;
	const scalar distance = -b/a;
	if (!(focus > frontVertex() && a < 0 && c < 0 && distance > 0 && std::isfinite(distance) &&
		  std::isfinite(-1/c) && std::isfinite(-focus/a)))
		throw std::invalid_argument("Lens cannot focus at this distance");
	if (anamorphic)
	{
		// Translate the last cemented pair to bring the horizontal
		// meridian to the same conjugate. The Y solution remains valid
		// because the translation does not change total air thickness.
		const auto first = m_surfaces.size()-3;
		auto residual = [&](scalar front) {
			scalar h = 1, slope = 1/distance, index = 1, prev = 0;
			for (size_t i = 0; i < m_surfaces.size(); ++i)
			{
				const auto &s = m_surfaces[i];
				const auto vertex = i < first ? s.z : front + (s.z-m_surfaces[first].z);
				h += slope*(vertex-prev)/index;
				slope -= h*(s.index-index)*s.curvature;
				index = s.index;
				prev = vertex;
			}
			return h + slope*(focus-prev);
		};
		scalar lo = 43, hi = 54;
		const bool sign = residual(lo) > 0;
		if ((residual(hi)>0) == sign)
			throw std::invalid_argument("Anamorphic focus outside front group travel");
		for (unsigned i = 0; i < 52; ++i)
		{
			const scalar mid = .5*(lo+hi);
			if ((residual(mid)>0) == sign) lo = mid;
			else hi = mid;
		}
		const auto shift = .5*(lo+hi) - m_surfaces[first].z;
		for (size_t i = first; i < m_surfaces.size(); ++i)
			m_surfaces[i].z += shift;
	}
	if (!m_settings.specialty.empty())
	{
		// Check physical separation after focus travel. The separation
		// of coaxial caps is monotonic in their shared radial coordinate.
		// With a spherical face beside a cylinder, the edge on the Y
		// axis is a second extremum because the cylindrical sag vanishes.
		for (size_t i = 0; i < m_surfaces.size(); ++i)
		{
			const auto &s = m_surfaces[i];
			if (!(std::abs(s.curvature)*s.clearRadius < 1))
				throw std::invalid_argument("Clear aperture exceeds lens radius");
			for (size_t j = 0; j < i; ++j)
			{
				const auto &prev = m_surfaces[j];
				const auto r = std::min(s.clearRadius, prev.clearRadius);
				const scalar left = prev.sag(r), right = s.sag(r);
				if (!(s.z > prev.z && s.z+right > prev.z+left &&
					  s.z+(s.cylinder ? 0 : right) > prev.z+(prev.cylinder ? 0 : left)))
					throw std::invalid_argument("Overlapping specialty lens surfaces");
			}
		}
	}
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

TripletLens::Sample TripletLens::trace(scalar filmX, scalar filmY, scalar u, scalar v,
									 scalar nm, scalar ghostSample) const
{
	const auto stop = m_irisAfter ? samplePupil(filmX, filmY, u, v) : sampleStop(u, v);
	if (!stop.inversePdf) return {};
	auto p = stop.point;
	auto dir = (p-v3s(filmX,filmY,-m_distance)).unit();
	// Projected solid angle of the sampled pupil times the sensor cosine.
	const scalar cos2 = dir.z()*dir.z();
	scalar weight = m_settings.exposure*stop.inversePdf*cos2*cos2/(m_distance*m_distance);
	const bool specialty = !m_settings.specialty.empty();
	const bool split = m_settings.specialty == "splitDiopter";
	if (specialty && nm != 0 && !(nm >= 380 && nm <= 780))
		throw std::invalid_argument("Lens wavelength outside 380-780 nm");
	const bool dispersive = specialty && nm != 0;
	const auto index = dispersive ? indices(nm) : std::array<scalar,4>{};
	const auto rates = specialty ? absorption(nm == 0 ? dLine : nm) : std::array<scalar,4>{};
	const auto size = m_surfaces.size();
	// Sample either the direct path or an ordered pair of reflecting
	// faces. The second lies behind the first along the film-to-scene
	// traversal. Other interfaces transmit at every encounter. This
	// proposal includes all two-reflection ghosts, including paths with
	// total internal reflection. No post-process image is added.
	size_t first = size, second = size;
	if (m_settings.ghosts)
	{
		constexpr scalar direct = .8;
		if (!(ghostSample >= 0 && ghostSample < 1))
			throw std::invalid_argument("Invalid ghost sample");
		if (ghostSample < direct)
			weight /= direct;
		else
		{
			const size_t pairs = size*(size-1)/2;
			auto id = std::min(pairs-1, size_t((ghostSample-direct)*pairs/(1-direct)));
			first = 1;
			while (id >= first) { id -= first; ++first; }
			second = id;
			weight *= pairs/(1-direct);
		}
	}
	const bool ghost = first != size;
	scalar n = 1;
	scalar rate = 0, depth = 0;
	bool backward = false;
	for (size_t i = 0; i < size; )
	{
		const auto &s = m_surfaces[i];
		if (m_irisAfter && i == m_irisAfter)
		{
			if (!(dir.z() > 0)) return {};
			const auto hit = p + dir*((m_settings.stopZ-p.z())/dir.z());
			if (!insideStop(hit)) return {};
		}
		// Reverse traversal solves the same cap equation with a negative
		// parameter. A cylinder has no Y component in its sag or normal.
		const auto d = backward ? dir.inverted() : dir;
		const auto q = v3s(p.x(),s.cylinder ? 0 : p.y(),p.z()-s.z);
		const scalar k = s.curvature;
		const scalar quadratic = s.cylinder ? k*(d.x()*d.x()+d.z()*d.z()) : k;
		const scalar b = d.z()-k*q.dot(d), c = k*q.dot(q)-2*q.z();
		const scalar det = b*b-quadratic*c;
		if (!(det > 0) || !std::isfinite(det) || (quadratic == 0 && b <= 0)) return {};
		const scalar root = std::sqrt(det);
		const scalar t = b >= 0 ? c/(b+root) : (b-root)/quadratic;
		if (!(backward ? t <= 0 : t >= 0) || !std::isfinite(t)) return {};
		depth += rate*std::abs(t);
		p = p+d*t;
		// Only the cap containing the prescribed vertex is physical.
		if (!(1-k*(p.z()-s.z) > 0 && p.x()*p.x()+p.y()*p.y() <= s.clearRadius*s.clearRadius)) return {};
		if (split && i >= size-2 && p.dot(m_cutNormal) >= m_settings.splitOffset)
		{
			// Open half of the filter. Reject rays hitting the blackened
			// cut face from either side and ghosts on the missing glass.
			if (backward || i == size-1 || first != size || !(dir.z() > 0)) return {};
			const auto &front = m_surfaces.back();
			const auto projection = dir.dot(m_cutNormal);
			if (projection < 0)
			{
				const auto edge = p + dir*((m_settings.splitOffset-p.dot(m_cutNormal))/projection);
				const auto r = std::hypot(edge.x(),edge.y());
				if (r <= front.clearRadius && edge.z() <= front.z+front.sag(r)) return {};
			}
			p = p + dir*((front.z-p.z())/dir.z());
			if (std::hypot(p.x(),p.y()) > front.clearRadius) return {};
			break;
		}
		const auto delta = v3s(p.x(),s.cylinder ? 0 : p.y(),p.z()-s.z);
		auto normal = (v3s::constZ-delta*k).unit();
		if (backward) normal.invert();
		// The film-side interface can only be visited in reverse when
		// selected for reflection. Its incident medium is then glass.
		const auto &target = backward && i ? m_surfaces[i-1] : s;
		const auto next = backward && i == 0 ? 1 : dispersive ? index[target.glass] : target.index;
		const scalar ci = std::min(1., normal.dot(dir)), eta = n/next;
		if (!(ci > 0)) return {};
		scalar ct;
		const scalar reflectance = GgxBrdf::dielectricFresnel(ci, eta, ct);
		if ((!backward && i == first) || (backward && i == second))
		{
			weight *= reflectance;
			if (!(weight > 0)) return {};
			dir = (dir-normal*(2*ci)).unit();
			first = size;
			backward = !backward;
		}
		else
		{
			if (!(ct > 0)) return {};
			// The radiance index ratios telescope because both ends are air.
			weight *= 1-reflectance;
			dir = (dir*eta+normal*(ct-eta*ci)).unit();
			n = next;
			rate = rates[target.glass];
		}
		if (backward) --i;
		else ++i;
	}
	if (!(dir.z() > 0)) return {};
	return {p, dir, depth > 0 ? weight*std::exp(-depth) : weight, ghost};
}
}
