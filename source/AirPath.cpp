#include "Scene.h"
#include "ArcBounds.h"
#include "HeatedAir.h"
#include "PerfStats.h"
#include "SpectralPath.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace vxCore
{
void Scene::buildHeatedAir()
{
	m_heatedAir.reset();
	const auto nodes = m_nodeDB->getNodesByType("vxHeatedAir");
	if (nodes.empty()) return;
	if (nodes.size() != 1) throw std::invalid_argument("Expected only one active vxHeatedAir");
	auto air = std::make_shared<HeatedAir>(HeatedAir::read(*nodes.front(), *m_nodeDB));
	if (air->uniform()) return;
	// A finite emitter requires an endpoint solve and its change of solid
	// angle. Existing volume integrals also assume a straight segment.
	if (!m_lights.empty() || !m_meshLights.empty() || hasVolumes())
		throw std::invalid_argument("vxHeatedAir supports dome illumination only, without vxVolume");
	m_heatedAir = std::move(air);
}

namespace
{
bool outsideAndLeaving(const v3s &p, const v3s &t, const v3s &lo, const v3s &hi)
{
	for (unsigned i = 0; i < 3; ++i)
		if ((p[i] <= lo[i] && t[i] <= 0) || (p[i] >= hi[i] && t[i] >= 0)) return true;
	return false;
}

// Nothing bends before the first entry. Avoid the reciprocal approximation
// in the general BVH slab test for very shallow angles here.
scalar entryDistance(const GradedRay::State &s, const v3s &lo, const v3s &hi, scalar limit)
{
	scalar near = 0, far = limit;
	for (unsigned i = 0; i < 3; ++i)
	{
		const scalar d = s.tangent[i], p = s.position[i];
		if (d == 0)
		{
			if (p <= lo[i] || p >= hi[i]) return limit;
			continue;
		}
		const scalar a = (lo[i]-p)/d, b = (hi[i]-p)/d;
		near = std::max(near, std::min(a,b));
		far = std::min(far, std::max(a,b));
		if (near >= far) return limit;
	}
	return near;
}
}

int Scene::traceIncoming(Ray &ray, Collision &hit) const
{
	if (!m_heatedAir || ray.m_vision == VisionType::kInterior || ray.ior() != 1)
		return throwStraight(ray, hit);
	const auto arrival = traceAir(ray, hit);
	ray.setDirection(arrival.tangent);
	return hit.isValid();
}

GradedRay::State Scene::traceAir(const Ray &launch, Collision &hit, scalar limit, scalar sag) const
{
	if (!(limit >= 0 && sag > 0 && std::isfinite(sag)))
		throw std::invalid_argument("Invalid heated-air path limit or sag");
	hit = Collision{};
	// One transport ray can make many geometric queries or be entirely
	// clear. Report one logical cast and one final outcome either way.
	PERF_COUNT(kAccelCast);
	struct Outcome
	{
		const Collision &hit;
		~Outcome()
		{
			if (hit.isValid()) PERF_COUNT(kCastHit);
			else PERF_COUNT(kCastMiss);
		}
	} outcome{hit};
	GradedRay::State s{launch.origin(),launch.direction().unit()};
	if (limit == 0) return s;
	const auto spectrum = SpectralPath::current();
	const unsigned nm = spectrum ? spectrum->nm : 0;
	const auto *air = heatedAir();
	const bool exterior = launch.m_vision != VisionType::kInterior && launch.ior() == 1;
	const scalar ambient = air && exterior ? air->ambient(nm) : launch.ior();

	// At infinity only the outgoing direction is meaningful. Leave the
	// reported geometric and optical lengths at the last finite endpoint.
	auto straight = [&](const Ray &ray, scalar distance) {
		if (intersectSegment(ray, hit, distance))
		{
			distance = s.position.distance(hit.position());
			s.position = hit.position();
		}
		else if (std::isfinite(distance))
			s.position += s.tangent*distance;
		else return;
		GradedRay::detail::accumulate(s.length,s.lengthResidual,distance);
		GradedRay::detail::accumulate(s.optical,s.opticalResidual,ambient*distance);
	};
	if (!air || air->uniform() || !exterior)
	{
		straight(launch,limit);
		return s;
	}

	const auto lo = air->lower(), hi = air->upper();
	scalar entry = entryDistance(s,lo,hi,limit);
	const auto field = [&](const v3s &p) { return air->sample(p,nm); };
	GradedRay::Tolerance tol;
	tol.sag = sag;
	tol.curvature = air->curvatureBound(nm);
	const scalar H = air->scaleHeight(), rate = air->heightRateBound();
	// Limit growth independently of the embedded error estimate. Even in
	// the weak tail no stage sequence may jump across the thermal layer.
	const scalar cap = std::min({1.5*H/rate,.25*air->edgeFade(),.5*air->terrainStep(),
								  .95*std::sqrt(8*sag/tol.curvature)});
	scalar proposal = cap;
	for (unsigned i = 0; i < 1000000; ++i)
	{
		const scalar remaining = limit-s.length;
		if (remaining <= 0) return s;
		// Merge consecutive guaranteed ambient intervals. Check the BVH
		// just once along the whole straight stretch, including first entry.
		scalar d = entry;
		entry = 0;
		for (unsigned j = 0; j < 1024 && d < remaining; ++j)
		{
			const auto point = s.position+s.tangent*d;
			if (outsideAndLeaving(point,s.tangent,lo,hi))
			{
				d = remaining;
				break;
			}
			// The global bound on terrain slope limits how fast the
			// ray can approach either edge of the thermal layer.
			const scalar y = field(point).height;
			if (y <= 10*H && y >= -2*H) break;
			const scalar vertical = y > 10*H ? -s.tangent.y() : s.tangent.y();
			const scalar approach = vertical + std::sqrt(std::max(0.,(rate*rate-1)*
				(s.tangent.x()*s.tangent.x()+s.tangent.z()*s.tangent.z())));
			if (approach <= 0)
			{
				d = remaining;
				break;
			}
			const scalar safe = std::max(y-10*H,-2*H-y)/approach;
			if (safe <= .25*cap) break;
			d = std::min(remaining,d+safe);
		}
		if (d > 0)
		{
			if (s.length == 0) straight(launch,d);
			else straight(Ray(s.position,s.tangent,launch.m_vision),d);
			if (hit.isValid() || d == remaining) return s;
			proposal = cap;
			continue;
		}

		const auto step = GradedRay::advance(s,std::min(cap,remaining),proposal,field,tol);
		const auto chord = step.end.position-s.position;
		const scalar span = chord.length();
		if (!(span > 0))
		{
			if (step.distance == remaining) return step.end;
			throw std::runtime_error("Heated-air step below spatial precision");
		}
		const ArcBounds arc(s.position,step.end.position,step.sag+tol.position);
		if (m_accel->mayIntersect(arc) || std::any_of(m_planes.begin(),m_planes.end(),
				[&](const auto &p) { return arc.mayIntersect(*p); }))
		{
			// Refine even if the original chord would have missed. Always
			// test the earlier subarc before advancing past a possible hit.
			if (step.sag > 1e-10)
			{
				proposal = step.distance*.5;
				continue;
			}
			if (intersectSegment(Ray(s.position,chord,launch.m_vision),hit,span))
			{
				const scalar fraction = std::min(1.,s.position.distance(hit.position())/span);
				auto event = GradedRay::integrate(s,step.distance*fraction,step.distance,field,tol);
				event.position = hit.position();
				return event;
			}
		}
		s = step.end;
		if (step.distance == remaining) return s;
		proposal = std::min(cap,step.next);
	}
	throw std::runtime_error("Heated-air path exceeded one million steps");
}
}
