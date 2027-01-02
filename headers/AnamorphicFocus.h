#pragma once
#include <cmath>
#include <cstddef>
#include <stdexcept>

namespace vxCore::optics {

// The sensor is already focused vertically. Translating the front cemented
// pair preserves total air thickness in that meridian. Solve for a common
// horizontal conjugate and return the corresponding X field scale in mm.
// Both Studio and the renderer use the same travel and chief-ray matrix.
template<class Surfaces>
double alignAnamorphic(Surfaces &surfaces, double scale, double focus, double distance)
{
    const auto first = surfaces.size()-3;
    auto height = [&](double front, double slope) {
        double h = 1, index = 1, prev = 0;
        for (std::size_t i = 0; i < surfaces.size(); ++i) {
            const auto &s = surfaces[i];
            const auto vertex = i < first ? s.z : front + (s.z-surfaces[first].z);
            h += slope*(vertex-prev)/index;
            slope -= h*(s.index-index)*s.curvature;
            index = s.index;
            prev = vertex;
        }
        return h + slope*(focus-prev);
    };
    double lo = 43*scale, hi = 54*scale;
    const bool sign = height(lo,1/distance) > 0;
    if ((height(hi,1/distance)>0) == sign)
        throw std::invalid_argument("Anamorphic focus outside front group travel");
    for (unsigned i = 0; i < 52; ++i) {
        const double mid = .5*(lo+hi);
        if ((height(mid,1/distance)>0) == sign) lo = mid;
        else hi = mid;
    }
    const auto front = .5*(lo+hi);
    const auto field = -focus/height(front,0);
    if (!(field>0 && std::isfinite(field)))
        throw std::invalid_argument("Invalid anamorphic horizontal field");
    const auto shift = front - surfaces[first].z;
    for (std::size_t i = first; i < surfaces.size(); ++i) surfaces[i].z += shift;
    return field;
}

} // namespace vxCore::optics
