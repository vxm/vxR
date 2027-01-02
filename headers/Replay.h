#pragma once
// Only the sparse replay target includes this code. Never draw random
// numbers here, even for logging. The event log follows depth-first order.
#ifdef VXR_REPLAY
#include "Color.h"
#include "PathRng.h"
#include <ostream>
#include <string>
#include <unordered_map>
namespace vxCore::Replay
{
inline std::ostream *output = nullptr;
// Sparse validation only. No sun targeting, no split, and a separately
// chosen length-only survival schedule to check the production estimator.
inline bool reference = false;
inline scalar survival(unsigned leg)
{
    if (leg < 192) return 1;
    const auto ratio = (leg + 128.) / (leg + 129.);
    return ratio * ratio;
}
inline std::unordered_map<const void *, std::string> names;
inline unsigned x, y, sample;
inline void event(const char *kind, const Color &value, scalar parameter = 0,
                  scalar parameter2 = 0, const void *object = nullptr)
{
    if (!output) return;
    auto found = names.find(object);
    *output << x << ' ' << y << ' ' << sample << ' ' << PathRng::bounce() << ' '
            << kind << ' ' << value.r() << ' ' << value.g() << ' ' << value.b()
            << ' ' << parameter << ' ' << parameter2 << ' '
            << (found == names.end() ? "-" : found->second) << '\n';
}
}
#define VXR_RECORD(...) vxCore::Replay::event(__VA_ARGS__)
#else
#define VXR_RECORD(...) ((void)0)
#endif
