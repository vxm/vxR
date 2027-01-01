#pragma once

#include "Vector.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace vxCore::GradedRay
{
// Geometric arc length is the independent variable. All lengths, including
// the optical length ∫ n ds, are in metres. The field supplies ∇n in m⁻¹.
struct State
{
	v3s position, tangent;
	scalar length = 0, optical = 0;
	scalar lengthResidual = 0, opticalResidual = 0;
};

struct Tolerance
{
	scalar position = 1e-10, angle = 1e-11, optical = 1e-10; // local error, angle in radians
	scalar sag = 1e-6; // maximum deviation from the visibility chord
	scalar curvature = 0; // optional upper bound on |∇n| / n along the whole step
};

struct Step
{
	State end;
	scalar distance, next, sag;
};

namespace detail
{
inline void accumulate(scalar &sum, scalar &residual, scalar value)
{
	const scalar delta = value-residual;
	const scalar updated = sum+delta;
	residual = (updated-sum)-delta;
	sum = updated;
}

inline bool positive(scalar x) { return x > 0 && std::isfinite(x); }
inline bool finite(const v3s &v)
{
	return std::isfinite(v.x()) && std::isfinite(v.y()) && std::isfinite(v.z());
}

struct Slope
{
	v3s velocity, curvature;
	scalar n;
};

// Dormand & Prince (1980), embedded RK 5(4), doi:10.1016/0771-050X(80)90013-3.
// The last stage is the fifth-order solution. The signed difference between
// the two quadratures estimates the local error without subtracting endpoints.
inline constexpr scalar abscissa[] = {1./5, 3./10, 4./5, 8./9, 1, 1};
inline constexpr scalar tableau[6][6] = {
	{1./5},
	{3./40, 9./40},
	{44./45, -56./15, 32./9},
	{19372./6561, -25360./2187, 64448./6561, -212./729},
	{9017./3168, -355./33, 46732./5247, 49./176, -5103./18656},
	{35./384, 0, 500./1113, 125./192, -2187./6784, 11./84}
};
inline constexpr scalar defect[] =
	{71./57600, 0, -71./16695, 71./1920, -17253./339200, 22./525, -1./40};
}

// Field(position) returns {n, gradient}. The caller bounds the step to
// resolve spatial features, including entry into a finite field's support.
// A discontinuity must terminate the step and be handled as an interface.
template<class Field>
Step advance(const State &start, scalar limit, scalar step, const Field &field, const Tolerance &tol = {})
{
	using detail::positive;
	if (!positive(limit) || !positive(step) || !positive(tol.position) || !positive(tol.angle) ||
		!positive(tol.optical) || !positive(tol.sag) || !(tol.curvature >= 0 && std::isfinite(tol.curvature)) ||
		!detail::finite(start.position) || !positive(start.tangent.length()))
		throw std::invalid_argument("Invalid graded ray, step or tolerance");

	auto slope = [&](const v3s &p, const v3s &t) {
		const auto f = field(p);
		if (!positive(f.n) || !detail::finite(f.gradient))
			throw std::domain_error("Expected finite index gradient and positive refractive index");
		return detail::Slope{t, (f.gradient - t*t.dot(f.gradient))/f.n, f.n};
	};
	std::array<detail::Slope,7> k;
	k[0] = slope(start.position, start.tangent.unit());
	scalar h = std::min(limit,step);
	for (unsigned attempt = 0; attempt < 32 && positive(h); ++attempt)
	{
		v3s p;
		scalar maxCurvature = k[0].curvature.length();
		for (unsigned i = 0; i < 6; ++i)
		{
			// Use stage differences relative to the initial derivative.
			// This preserves straight motion exactly for constant n.
			auto dx = k[0].velocity*detail::abscissa[i];
			auto dt = k[0].curvature*detail::abscissa[i];
			for (unsigned j = 1; j <= i; ++j)
			{
				const auto a = detail::tableau[i][j];
				dx += (k[j].velocity-k[0].velocity)*a;
				dt += (k[j].curvature-k[0].curvature)*a;
			}
			p = start.position + dx*h;
			const auto t = k[0].velocity + dt*h;
			if (!detail::finite(p) || !detail::finite(t))
				throw std::overflow_error("Nonfinite graded ray stage");
			k[i+1] = slope(p,t);
			maxCurvature = std::max(maxCurvature, k[i+1].curvature.length());
		}

		scalar meanIndex = k[0].n, dn = 0;
		v3s dx, dt;
		for (unsigned j = 2; j <= 6; ++j)
		{
			const auto delta = k[j].n-k[0].n;
			if (j < 6) meanIndex += delta*detail::tableau[5][j];
			dn += delta*detail::defect[j];
			dx += (k[j].velocity-k[0].velocity)*detail::defect[j];
			dt += (k[j].curvature-k[0].curvature)*detail::defect[j];
		}
		const auto norm = k[6].velocity.length();
		const auto error = std::max({dx.length()*h/tol.position, dt.length()*h/tol.angle,
									 std::abs(dn)*h/tol.optical, std::abs(norm-1)/tol.angle});
		// Linear interpolation deviates by at most max|x''| h²/8.
		// Absent a field bound, the stage maximum with a safety margin
		// is an estimate and cannot detect an unsampled narrow gradient.
		const auto sag = std::max(tol.curvature,1.25*maxCurvature)*h*h/8;
		const auto growth = std::min({4., error > 0 ? .9*std::pow(error,-.2) : 4.,
									  sag > 0 ? .95*std::sqrt(tol.sag/sag) : 4.});
		if (error <= 1 && sag <= tol.sag && positive(norm) && positive(meanIndex))
		{
			State end = start;
			end.position = p;
			end.tangent = k[6].velocity/norm;
			detail::accumulate(end.length,end.lengthResidual,h);
			detail::accumulate(end.optical,end.opticalResidual,h*meanIndex);
			if (!std::isfinite(end.length) || !std::isfinite(end.optical))
				throw std::overflow_error("Nonfinite graded ray length");
			return {end,h,h*growth,sag};
		}
		h *= std::clamp(growth,.1,.9);
	}
	throw std::runtime_error("Graded ray cannot meet the requested step tolerances");
}

// Advance to an exact requested arc distance, e.g. to replay the short
// final portion of a visibility chord. 'step' also caps future proposals.
template<class Field>
State integrate(State state, scalar length, scalar step, const Field &field, const Tolerance &tol = {})
{
	if (length == 0) return state;
	scalar travelled = 0, residual = 0, proposal = step;
	for (unsigned i = 0; i < 1000000; ++i)
	{
		const auto remaining = length-travelled;
		const auto segment = advance(state,remaining,proposal,field,tol);
		state = segment.end;
		if (segment.distance == remaining) return state;
		detail::accumulate(travelled,residual,segment.distance);
		if (travelled >= length) return state;
		proposal = std::min(step,segment.next);
	}
	throw std::runtime_error("Graded ray exceeded one million integration steps");
}
}
