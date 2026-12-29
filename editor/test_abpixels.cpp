#include "ABPixels.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;
using studio::ABPixels;
using studio::ABRGB;

namespace {

void check(bool ok, const char *reason) {
    if (!ok) throw std::runtime_error(reason);
}

struct Temp {
    fs::path dir = fs::temp_directory_path() / ("vxr_pixels_" + std::to_string(std::random_device{}()));
    Temp() { check(fs::create_directory(dir), "Could not create test directory"); }
    ~Temp() {
        std::error_code ec;
        fs::remove(dir/"a.npy", ec);
        fs::remove(dir/"b.npy", ec);
        fs::remove(dir, ec);
    }
};

std::string npy(std::string dimensions, const std::vector<ABRGB> &pixels, bool little = true) {
    std::string header = "{'descr': '";
    header += little ? '<' : '>';
    header += "f8', 'fortran_order': False, 'shape': (" + dimensions + "), }";
    header.append((64 - (11 + header.size())%64)%64, ' ');
    header += '\n';
    std::string bytes("\x93NUMPY\x01\x00", 8);
    bytes += char(header.size() % 256);
    bytes += char(header.size() / 256);
    bytes += header;
    const std::uint16_t one = 1;
    for (const auto &pixel : pixels) for (double value : pixel) {
        char raw[8];
        std::memcpy(raw, &value, sizeof raw);
        if (little != (*reinterpret_cast<const unsigned char *>(&one) != 0))
            std::reverse(raw, raw + 8);
        bytes.append(raw, sizeof raw);
    }
    return bytes;
}

void save(const fs::path &path, const std::string &bytes) {
    std::ofstream out(path, std::ios::binary);
    check(bool(out << bytes), "Writing test master failed");
}

void uhdPatches() {
    Temp temp;
    const auto path = temp.dir/"a.npy";
    // A sparse NPY exercises the actual UHD stride and single-master loader.
    const std::uint16_t one = 1;
    const auto header = npy("2160, 3840, 3", {}, *reinterpret_cast<const unsigned char *>(&one) != 0);
    std::ofstream out(path, std::ios::binary);
    out << header;
    auto put = [&](std::size_t x, std::size_t y, ABRGB value) {
        out.seekp(header.size() + (y*3840 + x)*sizeof(ABRGB));
        out.write(reinterpret_cast<const char *>(value.data()), sizeof(ABRGB));
    };
    put(0, 0, {900,0,0});
    // Copper Court's preview marker (276,148) covers [272,281) x [144,153).
    put(272*6-1, 144*6, {1,0,0});
    put(272*6, 144*6, {2916,0,0});
    put(1659, 891, {0,0,2916});
    put(281*6-1, 153*6-1, {0,2916,0});
    put(281*6-1, 153*6, {0,1,0});
    put(3839, 2159, {0,900,0});
    out.close();
    check(bool(out), "Writing sparse UHD fixture failed");

    const auto image = ABPixels::load(path, path);
    check(image.patchSize() == 54 && image.identical && !image.blackA && !image.blackB &&
          image.rmse == 0 && image.maxAbs == 0, "Wrong single-master UHD statistics");
    check(image.meanA(1659,891) == ABRGB{1,1,1} && image.meanB(1659,891) == ABRGB{1,1,1} &&
          image.meanDelta(1659,891) == ABRGB{}, "UHD marker did not preserve the preview footprint");
    check(image.meanB(1659,891,0) == ABRGB{0,0,2916} && image.meanA(1659,891,1) == ABRGB{0,0,324},
          "Explicit pixel radii changed with resolution");
    check(image.meanA(3,3) == ABRGB{1,0,0} && image.meanB(3837,2157) == ABRGB{0,1,0},
          "Promoted corner patches should span 30 x 30 pixels");
    check(image.meanA(0,0) == ABRGB{900./729,0,0} && image.meanB(3839,2159) == ABRGB{0,900./784,0},
          "UHD corner patches must clip the half-open bounds before dividing");
}

void compare() {
    Temp temp;
    const auto a = temp.dir/"a.npy", b = temp.dir/"b.npy";
    const std::vector<ABRGB> data{{1,2,3}, {0,0,0}, {5,6,7}, {8,9,10}, {11,12,13}, {14,15,16}};
    const auto input = npy("2, 3, 3", data);
    save(a, input);
    const auto reject = [&]() {
        try { (void)ABPixels::load(a,b); } catch (const std::runtime_error &) { return; }
        throw std::runtime_error("Accepted an invalid master");
    };
    reject(); // Missing B
    save(b, npy("2, 3, 3", data, false));
    const auto control = ABPixels::load(a,b);
    check(control.identical && control.rmse == 0 && control.maxAbs == 0, "A/A should match across byte orders");
    check(!control.blackA && !control.blackB && control.width == 3 && control.height == 2, "Invalid dimensions or flags");
    check(control.a(0,1) == data[3] && control.b(2,1) == data[5], "Wrong row order");
    check(control.meanA(0,0,1) == ABRGB{5,5.75,6.5}, "Patch did not clip at image edge");
    check(control.meanB(2,0,0) == data[2], "Single pixel patch failed");
    check(control.meanDelta(1,1) == ABRGB{}, "A/A patch should be zero");

    auto changed = data;
    changed[4] = {8,16,13};
    save(b, npy("2, 3, 3", changed));
    const auto diff = ABPixels::load(a,b);
    check(!diff.identical && diff.maxAbs == 4 && std::abs(diff.rmse - std::sqrt(25./18)) < 1e-15,
          "Expected per-channel linear RMSE and absolute maximum");
    check(diff.delta(1,1) == ABRGB{-3,4,0} && diff.meanDelta(0,1,1) == ABRGB{-.75,1,0}, "Incorrect signed change");
    const auto invalid = [&](const std::string &bytes) { save(b, bytes); reject(); };
    invalid("truncated");
    invalid(input.substr(0, 12));
    invalid(input.substr(0, input.size()-1));
    invalid(input + "!");
    invalid(npy("3, 2, 3", data));
    invalid(npy("2, 3, 4", data));
    invalid(npy("0, 3, 3", {}));
    invalid(npy("9223372036854775808, 9223372036854775808, 3", {}));
    invalid(std::string(input).replace(input.find("f8"), 2, "f4"));
    invalid(std::string(input).replace(input.find("False"), 5, "True "));
    for (const double bad : {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
        changed[0][2] = bad;
        invalid(npy("2, 3, 3", changed));
    }

    save(a, npy("1, 1, 3", {{0,0,0}}));
    const auto single = ABPixels::load(a,a);
    check(single.patchSize() == 9 && single.identical && single.blackA && single.blackB &&
          single.b(0,0) == ABRGB{} && single.delta(0,0) == ABRGB{}, "Black single-master comparison failed");
    save(b, npy("1, 1, 3", {{-0.,0,0}}));
    const auto zeros = ABPixels::load(a,b);
    check(zeros.blackA && zeros.blackB && !zeros.identical && zeros.rmse == 0, "Lost signed zero or valid black image");
    for (const double v : {1e-280, 1e280}) {
        save(b, npy("1, 1, 3", {{v,-v,v}}));
        const auto hdr = ABPixels::load(a,b);
        check(hdr.blackA && !hdr.blackB && hdr.rmse == v, "Squared errors overflowed or underflowed");
    }
    const auto max = std::numeric_limits<double>::max();
    save(a, npy("1, 3, 3", {{0,0,0}, {0,0,0}, {0,0,0}}));
    save(b, npy("1, 3, 3", {{max,1e30,0}, {max,3,0}, {max,-1e30,0}}));
    check(ABPixels::load(a,b).meanDelta(0,0) == ABRGB{max,1.,0}, "Mean lost range or cancellation precision");
}

} // namespace

int main() try {
    compare();
    uhdPatches();
    std::cout << "RGB64 comparisons passed\n";
    return 0;
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
