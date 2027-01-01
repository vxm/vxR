#include "HeatedAir.h"
#include "SceneParser.h"
#include "TriangleMesh.h"

#include <array>
#include <cmath>
#include <sstream>
#include <stdexcept>

namespace vxCore
{
namespace
{
// Ciddor (1996), dry component only, fixed 450 ppm CO2. The molar
// mass and gas constant cancel between the two dry densities.
struct ValueSlope { scalar value, slope; };
ValueSlope thermalDenominator(scalar c, scalar p)
{
	// T Z and its derivative w.r.t. Celsius at fixed pressure.
	constexpr scalar a0 = 1.58123e-6, a1 = -2.9331e-8, a2 = 1.1043e-10, d = 1.83e-11;
	const scalar kelvin = c + 273.15;
	const scalar correction = d*p*p/kelvin;
	return {kelvin - p*(a0 + c*(a1 + c*a2)) + correction,
			1 - p*(a1 + 2*a2*c) - correction/kelvin};
}

scalar densityFactor(scalar pressure)
{
	return pressure/101325 * thermalDenominator(15,101325).value;
}

scalar refractivity(unsigned nm)
{
	static const auto table = [] {
		std::array<scalar,401> values{};
		for (unsigned i = 0; i < values.size(); ++i)
		{
			const auto sigma = 1000./(i+380);
			const auto s = sigma*sigma;
			values[i] = 1e-8*(5792105/(238.0185-s) + 167917/(57.362-s));
		}
		return values;
	}();
	if (!nm) nm = 550;
	if (nm < 380 || nm > 780) throw std::out_of_range("Air wavelength outside 380-780 nm");
	return table[nm-380];
}

// Smootherstep and derivative. Exactly constant beyond the transition.
ValueSlope ramp(scalar x)
{
	if (x <= 0) return {0,0};
	if (x >= 1) return {1,0};
	return {x*x*x*(10 + x*(6*x-15)), 30*x*x*(1-x)*(1-x)};
}

ValueSlope edge(scalar x, scalar low, scalar high, scalar width)
{
	const bool left = x-low < high-x;
	const auto f = ramp((left ? x-low : high-x)/width);
	return {f.value, f.slope*(left ? 1 : -1)/width};
}

// Extend the field smoothly just inside the sand so that an integration
// stage can cross a surface before visibility trims the trajectory.
ValueSlope profile(scalar x)
{
	const auto fade = x >= 0 ? ramp((10-x)*.5) : ramp(x+2);
	const scalar r = x >= 0 ? 1 : 1/std::sqrt(1 + 100*x*x);
	const scalar e = std::exp(-x*r);
	return {e*fade.value, e*(fade.slope*(x >= 0 ? -.5 : 1.) - fade.value*r*r*r)};
}

// Uniform cubic B-spline basis. The derivative is a convex combination
// of first differences. Repeated end samples extend the boundary.
struct Axis
{
	std::size_t index[4];
	scalar weight[4], slope[4];
	Axis(scalar u, std::size_t n)
	{
		u = std::clamp(u, 0., scalar(n-1));
		const auto i = std::size_t(u);
		const auto t = u-i, a = 1-t;
		index[0] = i ? i-1 : 0;
		index[1] = i;
		index[2] = std::min(n-1,i+1);
		index[3] = std::min(n-1,i+2);
		weight[0] = a*a*a/6;
		weight[1] = (4 + t*t*(3*t-6))/6;
		weight[2] = (4 + a*a*(3*a-6))/6;
		weight[3] = t*t*t/6;
		slope[0] = -.5*a*a;
		slope[1] = 1.5*t*t-2*t;
		slope[2] = 2*a-1.5*a*a;
		slope[3] = .5*t*t;
	}
};

// HeightField.cpp emits row-major world vertices. Reuse them rather
// than loading a second copy of the source file with a new transform.
struct Grid
{
	const std::vector<v3s> &v;
	std::size_t nx = 1, nz;
	scalar x, z, dx, dz;
	explicit Grid(TriangleMesh &mesh) : v(mesh.vertices())
	{
		auto invalid = [] { throw std::invalid_argument("Heated air requires a regular world X/Z height field"); };
		if (v.size() < 4) invalid();
		x = v.front().x();
		z = v.front().z();
		while (nx < v.size() && v[nx].z() == z) ++nx;
		nz = v.size()/nx;
		if (nx < 2 || nz < 2 || nx*nz != v.size()) invalid();
		dx = (v[nx-1].x()-x)/(nx-1);
		dz = (v.back().z()-z)/(nz-1);
		if (!(dx > 0 && dz > 0 && std::isfinite(dx) && std::isfinite(dz))) invalid();
		for (std::size_t j = 0; j < nz; ++j)
			for (std::size_t i = 0; i < nx; ++i)
			{
				const auto &p = v[i+nx*j];
				if (!(std::abs(p.x()-(x+i*dx)) <= 1e-8*dx && std::abs(p.z()-(z+j*dz)) <= 1e-8*dz &&
					  std::isfinite(p.y()))) invalid();
			}
	}

	scalar height(scalar u, scalar w) const
	{
		// Use the same short diagonal as buildHeightField for an overlay
		// with different resolution. Aligned grids use their actual knots.
		const auto i = std::min(nx-2,std::size_t(u)), j = std::min(nz-2,std::size_t(w));
		const auto a = v[j*nx+i].y(), b = v[j*nx+i+1].y();
		const auto c = v[(j+1)*nx+i].y(), d = v[(j+1)*nx+i+1].y();
		u -= i;
		w -= j;
		if (std::abs(a-d) <= std::abs(b-c))
			return u < w ? a + w*(c-a) + u*(d-c) : a + u*(b-a) + w*(d-b);
		return u+w < 1 ? a + u*(b-a) + w*(c-a) : d + (1-w)*(b-d) + (1-u)*(c-d);
	}
};
}

HeatedAir::HeatedAir(const Settings &s, scalar y, scalar half)
	: m_settings(s), m_lower(-half,y-2*s.scaleHeight,-half), m_upper(half,y+10*s.scaleHeight,half),
	  m_flatY(y)
{
	if (!(s.ambientC >= -40 && s.surfaceC >= s.ambientC && s.surfaceC <= 100 &&
		  s.pressurePa >= 80000 && s.pressurePa <= 120000))
		throw std::invalid_argument("Expected -40 <= ambientC <= surfaceC <= 100 and pressurePa in [80000,120000]");
	if (!(s.scaleHeight > 0 && std::isfinite(s.scaleHeight) && s.edgeFade > 0 && s.edgeFade <= half &&
		  std::isfinite(half) && std::isfinite(y) && std::isfinite(m_lower.y()) && std::isfinite(m_upper.y())))
		throw std::invalid_argument("Invalid heated-air layer dimensions");
	m_ambientScale = densityFactor(s.pressurePa)/thermalDenominator(s.ambientC,s.pressurePa).value;
}

HeatedAir HeatedAir::read(const Node &node, SceneParser &db)
{
	Settings s;
	std::string terrain;
	for (const auto &[key, attr] : node.attributes())
	{
		if (key == "active") continue; // Already handled by SceneParser.
		if (key == "terrain" && attr.valueType == ValueType::kString)
		{
			terrain = attr.asString();
			continue;
		}
		if (attr.valueType != ValueType::kScalar && attr.valueType != ValueType::kInt)
			throw std::invalid_argument(node.name()+": invalid heated-air field "+key);
		const scalar value = attr.valueType == ValueType::kInt ? attr.asInt() : attr.asScalar();
		if (key == "ambientC") s.ambientC = value;
		else if (key == "surfaceC") s.surfaceC = value;
		else if (key == "pressurePa") s.pressurePa = value;
		else if (key == "edgeFade") s.edgeFade = value;
		else if (key == "scaleHeight") s.scaleHeight = value;
		else throw std::invalid_argument(node.name()+": unknown heated-air field "+key);
	}
	std::istringstream names(terrain);
	std::string name;
	auto grid = [&]() {
		const auto source = db.getNodeByName(name);
		if (!source || !source->node() || source->type() != "vxHeightField")
			throw std::invalid_argument(node.name()+": missing heated-air terrain "+name);
		return Grid(*std::static_pointer_cast<TriangleMesh>(source->node()));
	};
	if (!(names >> name)) throw std::invalid_argument(node.name()+": expected terrain names");
	const auto base = grid();
	HeatedAir air(s,0,.5*std::min(base.v.back().x()-base.x,base.v.back().z()-base.z));
	air.m_dx = base.dx;
	air.m_dz = base.dz;
	air.m_nx = base.nx;
	air.m_nz = base.nz;
	auto &heights = air.m_heights;
	heights.reserve(base.v.size());
	for (const auto &p : base.v) heights.push_back(p.y());
	while (names >> name)
	{
		const auto bed = grid();
		for (std::size_t i = 0; i < heights.size(); ++i)
		{
			const auto &p = base.v[i];
			const auto u = (p.x()-bed.x)/bed.dx, w = (p.z()-bed.z)/bed.dz;
			if (u >= 0 && u <= bed.nx-1 && w >= 0 && w <= bed.nz-1)
				heights[i] = std::max(heights[i],bed.height(u,w));
		}
	}
	const auto limits = std::minmax_element(heights.begin(),heights.end());
	air.m_lower = {base.x,*limits.first-2*s.scaleHeight,base.z};
	air.m_upper = {base.v.back().x(),*limits.second+10*s.scaleHeight,base.v.back().z()};
	scalar mx = 0, mz = 0;
	for (std::size_t i = 0; i < heights.size(); ++i)
	{
		if (i % base.nx) mx = std::max(mx,std::abs(heights[i]-heights[i-1])/base.dx);
		if (i >= base.nx) mz = std::max(mz,std::abs(heights[i]-heights[i-base.nx])/base.dz);
	}
	air.m_heightRate = std::sqrt(1+mx*mx+mz*mz);
	return air;
}

HeatedAir::Ground HeatedAir::ground(scalar x, scalar z) const
{
	if (m_heights.empty()) return {m_flatY,0,0};
	const Axis a((x-m_lower.x())/m_dx,m_nx), b((z-m_lower.z())/m_dz,m_nz);
	Ground h{0,0,0};
	for (unsigned j = 0; j < 4; ++j)
	{
		const auto *row = m_heights.data()+m_nx*b.index[j];
		scalar value = 0, derivative = 0;
		for (unsigned i = 0; i < 4; ++i)
		{
			const auto y = row[a.index[i]];
			value += y*a.weight[i];
			derivative += y*a.slope[i];
		}
		h.y += b.weight[j]*value;
		h.dx += b.weight[j]*derivative;
		h.dz += b.slope[j]*value;
	}
	h.dx = x < m_lower.x() || x > m_upper.x() ? 0 : h.dx/m_dx;
	h.dz = z < m_lower.z() || z > m_upper.z() ? 0 : h.dz/m_dz;
	return h;
}

scalar HeatedAir::ambient(unsigned nm) const
{
	return 1 + m_ambientScale*refractivity(nm);
}

scalar HeatedAir::curvatureBound(unsigned nm) const
{
	// The dry density denominator D=T Z increases with temperature and
	// D' < 1.006 on the full extension. n >= 1. Each ramp derivative is
	// <= 15/8. Where the lower ramp varies (u <= -1), r^3 < .001.
	// The upper ramp varies only at u >= 8 where exp(-u) < .001.
	const auto &s = m_settings;
	const auto maxTempSlope = (s.surfaceC-s.ambientC)*std::exp(.1)*
		(1.876*m_heightRate/s.scaleHeight + std::sqrt(2.)*1.875/s.edgeFade);
	const auto minD = thermalDenominator(s.ambientC,s.pressurePa).value;
	return maxTempSlope*1.006*m_ambientScale*refractivity(nm)/minD;
}

HeatedAir::Sample HeatedAir::sample(const v3s &position, unsigned nm) const
{
	if (!(std::isfinite(position.x()) && std::isfinite(position.y()) && std::isfinite(position.z())))
		throw std::invalid_argument("Expected finite heated-air position");
	const auto &s = m_settings;
	const auto h = ground(position.x(),position.z());
	const auto height = position.y()-h.y;
	const v3s slope(-h.dx,1,-h.dz);
	const auto u = height/s.scaleHeight;
	if (uniform() || u <= -2 || u >= 10 || position.x() <= m_lower.x() || position.x() >= m_upper.x() ||
		position.z() <= m_lower.z() || position.z() >= m_upper.z())
		return {ambient(nm),v3s::zero,height,slope};

	const auto fx = edge(position.x(),m_lower.x(),m_upper.x(),s.edgeFade);
	const auto fz = edge(position.z(),m_lower.z(),m_upper.z(),s.edgeFade);
	const auto fy = profile(u);
	const auto delta = s.surfaceC - s.ambientC;
	const auto t = s.ambientC + delta*fx.value*fy.value*fz.value;
	const auto td = thermalDenominator(t,s.pressurePa);
	const auto n1 = refractivity(nm)*densityFactor(s.pressurePa)/td.value;
	const auto grad = slope*(fx.value*fz.value*fy.slope/s.scaleHeight) +
		v3s(fx.slope*fz.value,0,fx.value*fz.slope)*fy.value;
	return {1+n1,grad*(-delta*n1*td.slope/td.value),height,slope};
}
}
