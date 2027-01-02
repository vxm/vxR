#pragma once
#include "ABPixels.h"
#include <algorithm>
#include <cmath>

namespace studio {

enum class ABChannel { RGB, Y, Red, Green, Blue };
struct ABDisplay {
    double ev = 0;
    ABChannel channel = ABChannel::RGB;
};

// Mirror MathUtils::displayColor without linking the renderer into Studio.
// Input is the unfiltered NPY master. As in LiveView, round to 8-bit sRGB
// without the PNG writer's dither. Exposure is relative to the stored image.
inline std::array<unsigned char,3> displayRGB(const ABRGB &c, ABDisplay settings) {
    auto rgb = c;
    switch (settings.channel) {
        case ABChannel::RGB: break;
        case ABChannel::Y: rgb.fill(luminance(c)); break;
        case ABChannel::Red: rgb.fill(c[0]); break;
        case ABChannel::Green: rgb.fill(c[1]); break;
        case ABChannel::Blue: rgb.fill(c[2]); break;
    }
    for (auto &v : rgb) v = std::max(0., v);
    const double peak = std::max({rgb[0], rgb[1], rgb[2]});
    if (!peak || !std::isfinite(peak) || !std::isfinite(settings.ev)) return {};
    if (peak > 1e100 || std::abs(settings.ev) > 128) {
        // Keep channel ratios even if the exposed pixel or its square
        // would overflow. At peak 256 even pure blue saturates the curve.
        const double stops = std::log2(peak) + settings.ev;
        if (stops < -42) return {};
        const double target = std::exp2(std::min(stops, 8.));
        for (auto &v : rgb) v = (v / peak) * target;
    } else {
        const double gain = std::exp2(settings.ev);
        for (auto &v : rgb) v *= gain;
    }

    // The renderer uses these coefficients for the filmic shoulder.
    // The Y inspection channel above uses Studio's measurement weights.
    const double y = .2126729*rgb[0] + .7151522*rgb[1] + .0721750*rgb[2];
    if (!(y > 1e-12)) return {};
    const double mapped = y*(2.51*y + .03) / (y*(2.43*y + .59) + .14);
    const double scale = std::min(mapped, 1.) / y;
    auto encode = [scale](double v) {
        const double x = std::min(v*scale, 1.);
        const double srgb = x <= .0031308 ? 12.92*x : 1.055*std::pow(x, 1./2.4) - .055;
        return static_cast<unsigned char>(std::lround(255*srgb));
    };
    if (settings.channel != ABChannel::RGB) {
        const auto grey = encode(rgb[0]);
        return {grey, grey, grey};
    }
    return {encode(rgb[0]), encode(rgb[1]), encode(rgb[2])};
}

} // namespace studio
