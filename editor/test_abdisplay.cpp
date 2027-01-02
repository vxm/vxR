#include "ABDisplay.h"
#include <iostream>
#include <limits>

int main() {
    using namespace studio;
    int failures = 0;
    auto expect = [&](const char *name, const ABRGB &c, ABDisplay settings,
                      std::array<unsigned char,3> expected) {
        const auto actual = displayRGB(c, settings);
        if (actual != expected) {
            std::cerr << name << " yielded " << +actual[0] << ' ' << +actual[1] << ' ' << +actual[2] << '\n';
            ++failures;
        }
    };
    // Independent reference bytes for the renderer's filmic and sRGB curves.
    expect("black", {0,0,0}, {}, {0,0,0});
    expect("linear toe", {.003,.003,.003}, {}, {3,3,3});
    expect("mid-grey", {.18,.18,.18}, {}, {141,141,141});
    expect("white", {1,1,1}, {}, {232,232,232});
    expect("clamp before shoulder", {-1,.2,.35}, {}, {0,147,190});
    expect("highlight hue", {8,2,.4}, {}, {255,204,98});
    expect("recover highlight", {8,2,.4}, {-4}, {224,120,54});
    expect("fractional stop", {.35,.65,.08}, {-2.5}, {78,105,36});
    expect("Y before shoulder", {1,0,0}, {0,ABChannel::Y}, {153,153,153});
    expect("red", {.09,.5,2}, {1,ABChannel::Red}, {141,141,141});
    expect("green", {.09,.5,2}, {1,ABChannel::Green}, {232,232,232});
    expect("blue", {.09,.5,2}, {-1,ABChannel::Blue}, {232,232,232});
    const auto large = std::numeric_limits<double>::max();
    expect("overflowing exposure", {large,large,large}, {64}, {255,255,255});
    expect("preserve ratios", {large,large*.25,large*.05}, {64}, displayRGB({80,20,4}, {}));
    expect("very dark", {1,1,1}, {-large}, {0,0,0});
    expect("extreme compensation", {0x1p-1022,0x1p-1022,0x1p-1022}, {1022}, {232,232,232});
    return failures ? 1 : 0;
}
