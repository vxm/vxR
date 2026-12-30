#include "PixelIO.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>

namespace studio {
namespace pixelio {

static_assert(std::numeric_limits<double>::is_iec559 && sizeof(double) == 8 && sizeof(ABRGB) == 24);

// Only accept the v1, C-order RGB64 format emitted by headers/RgbNpy.h.
// Limit allocations even for sparse files with a plausible payload size.
constexpr std::size_t maxPixels = 16'777'216;

Reader::Reader(const std::filesystem::path &path)
    : path_(path), in(path, std::ios::binary | std::ios::ate) {
    const auto error = [&](const char *reason) {
        return std::runtime_error(path.filename().string() + " — " + reason);
    };
    if (!in) throw error("Cannot open RGB64 master");
    const std::streamoff length = in.tellg();
    in.seekg(0);
    unsigned char prefix[10];
    if (!in.read(reinterpret_cast<char *>(prefix), sizeof prefix) ||
        std::memcmp(prefix, "\x93NUMPY\x01\x00", 8))
        throw error("Expected a vxR NPY v1 file");

    std::string header(prefix[8] + 256u * prefix[9], ' ');
    if (header.empty() || !in.read(header.data(), header.size()) || header.back() != '\n')
        throw error("Missing or truncated NPY header");
    std::string_view rest(header.data(), header.size()-1);
    auto expect = [&](std::string_view token) {
        if (rest.substr(0, token.size()) != token) throw error("Expected a C-order vxR RGB64 image");
        rest.remove_prefix(token.size());
    };
    auto dimension = [&]() {
        std::size_t n = 0;
        const auto result = std::from_chars(rest.data(), rest.data() + rest.size(), n);
        if (result.ec != std::errc{} || !n) throw error("Invalid image dimensions");
        rest.remove_prefix(result.ptr - rest.data());
        return n;
    };
    expect("{'descr': '");
    const bool little = !rest.empty() && rest.front() == '<';
    expect(little ? "<" : ">");
    expect("f8', 'fortran_order': False, 'shape': (");
    const auto h = dimension();
    expect(", ");
    const auto w = dimension();
    expect(", 3), }");
    if (rest.find_first_not_of(' ') != std::string_view::npos) throw error("Invalid NPY padding");
    if (w > maxPixels / h) throw error("Image exceeds the 16-megapixel comparison limit");
    width = w;
    height = h;
    offset_ = in.tellg();
    if (offset_ < 0 || length - offset_ != std::streamoff(w*h*sizeof(ABRGB)))
        throw error("Pixel data size does not match the header");
    const std::uint16_t one = 1;
    swap_ = little != (*reinterpret_cast<const unsigned char *>(&one) != 0);
}

void Reader::seek(std::size_t x, std::size_t y) {
    if (x >= width || y >= height) throw std::out_of_range("Pixel outside image");
    in.seekg(offset_ + std::streamoff((y*width+x)*sizeof(ABRGB)));
}

void Reader::read(ABRGB *pixels, std::size_t count) {
    if (!in.read(reinterpret_cast<char *>(pixels), count*sizeof(ABRGB)))
        throw std::runtime_error(path_.filename().string() + " — Truncated RGB64 pixels");
    if (swap_) {
        for (auto p = pixels; p != pixels+count; ++p) for (double &value : *p) {
            auto *bytes = reinterpret_cast<unsigned char *>(&value);
            std::reverse(bytes, bytes + sizeof value);
        }
    }
    for (auto p = pixels; p != pixels+count; ++p) for (double value : *p)
        if (!std::isfinite(value))
            throw std::runtime_error(path_.filename().string() + " — RGB64 pixels contain NaN or infinity");
}

} // namespace pixelio

namespace {
std::vector<ABRGB> readFrame(const std::filesystem::path &path, std::size_t &width, std::size_t &height) {
    pixelio::Reader reader(path);
    if (width && (width != reader.width || height != reader.height))
        throw std::runtime_error(path.filename().string() + " — A and B have different dimensions");
    width = reader.width;
    height = reader.height;
    std::vector<ABRGB> image(width*height);
    reader.read(image.data(), image.size());
    return image;
}
} // namespace

ABPixels ABPixels::load(const std::filesystem::path &aNPY, const std::filesystem::path &bNPY) {
    ABPixels image;
    image.left_ = readFrame(aNPY, image.width, image.height);
    if (aNPY==bNPY) {
        image.identical=true;
        image.blackA=image.blackB=std::all_of(image.left_.begin(),image.left_.end(),
            [](const ABRGB &v){ return v==ABRGB{}; });
        return image;
    }
    image.right_ = readFrame(bNPY, image.width, image.height);
    const auto n = image.left_.size();
    image.identical = !std::memcmp(image.left_.data(), image.right_.data(), n*sizeof(ABRGB));
    image.blackA = image.blackB = true;
    for (std::size_t i = 0; i < n; ++i) for (unsigned c = 0; c < 3; ++c) {
        const double a = image.left_[i][c], b = image.right_[i][c];
        if (a != 0) image.blackA = false;
        if (b != 0) image.blackB = false;
        image.maxAbs = std::max(image.maxAbs, std::abs(b-a));
    }
    if (!std::isfinite(image.maxAbs)) throw std::runtime_error("B minus A exceeds the RGB64 range");
    if (image.maxAbs > 0) {
        // Scale first so neither very bright highlights nor tiny differences
        // leave binary64 range when squared.
        pixelio::Sum squares;
        for (std::size_t i = 0; i < n; ++i) for (unsigned c = 0; c < 3; ++c) {
            const double d = (image.right_[i][c] - image.left_[i][c])/image.maxAbs;
            squares.add(d*d);
        }
        image.rmse = image.maxAbs * std::sqrt(squares.value() / (3*n));
    }
    return image;
}

std::size_t ABPixels::index(std::size_t x, std::size_t y) const {
    if (x >= width || y >= height) throw std::out_of_range("Pixel outside image");
    return y*width + x;
}

ABRGB ABPixels::a(std::size_t x, std::size_t y) const { return left_.at(index(x,y)); }
ABRGB ABPixels::b(std::size_t x, std::size_t y) const { return (right_.empty()?left_:right_).at(index(x,y)); }
ABRGB ABPixels::delta(std::size_t x, std::size_t y) const {
    const auto l = a(x,y), r = b(x,y);
    return {r[0]-l[0], r[1]-l[1], r[2]-l[2]};
}

ABRGB ABPixels::meanA(std::size_t x, std::size_t y, std::optional<std::size_t> radius) const {
    return pixelio::patch(pixelio::bounds(width,height,patchSize(),x,y,radius),
                          [&](auto i, auto j) { return a(i,j); });
}
ABRGB ABPixels::meanB(std::size_t x, std::size_t y, std::optional<std::size_t> radius) const {
    return pixelio::patch(pixelio::bounds(width,height,patchSize(),x,y,radius),
                          [&](auto i, auto j) { return b(i,j); });
}
ABRGB ABPixels::meanDelta(std::size_t x, std::size_t y, std::optional<std::size_t> radius) const {
    return pixelio::patch(pixelio::bounds(width,height,patchSize(),x,y,radius),
                          [&](auto i, auto j) { return delta(i,j); });
}

} // namespace studio
