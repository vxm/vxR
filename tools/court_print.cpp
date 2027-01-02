// Optional 16-bit SDR print of an existing scene-linear EXR or RGB64 NPY.
// Work in binary64. Neither the master nor vxR's reference transform changes.
#include "PixelIO.h"
#include "tinyexr.h"
#include <png.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>

namespace {
using studio::ABRGB;
namespace fs = std::filesystem;

ABRGB printColor(ABRGB rgb) {
    for (auto &v:rgb) {
        if (!std::isfinite(v)) throw std::runtime_error("Non-finite input");
        v=std::max(v,0.);
    }
    const double peak=*std::max_element(rgb.begin(),rgb.end());
    if (peak==0) return {};
    for (auto &v:rgb) v/=peak;
    const double unit=.2126729*rgb[0]+.7151522*rgb[1]+.0721750*rgb[2];
    const double y=unit*peak;
    // Keep middle grey close to vxR's default, lift the toe slightly and
    // approach white asymptotically. Reciprocal form avoids overflow.
    const double f=y<=1 ? y*(2.51*y+.06)/(y*(2.56*y+.67)+.14)
                        : (2.51+.06/y)/(2.56+(.67+.14/y)/y);
    const double scaled=f/unit;
    const double chroma=scaled-f, room=1-f, knee=.75*room;
    // Compress excursions toward neutral along constant luminance.
    double k=1;
    if (chroma>knee) {
        const double t=(chroma-knee)/(room-knee);
        k=(knee+(room-knee)*t/(1+t))/chroma;
    }
    for (auto &v:rgb) {
        double c=std::clamp(f+(scaled*v-f)*k,0.,1.);
        v=c<=.0031308 ? 12.92*c : 1.055*std::pow(c,1./2.4)-.055;
    }
    return rgb;
}

void save(const fs::path &file,int w,int h,const std::vector<unsigned char> &pixels) {
    std::unique_ptr<FILE,decltype(&std::fclose)> out(std::fopen(file.string().c_str(),"wbx"),std::fclose);
    if (!out) throw std::runtime_error("Choose a new writable PNG path");
    auto png=png_create_write_struct(PNG_LIBPNG_VER_STRING,nullptr,nullptr,nullptr);
    if (!png) throw std::runtime_error("Cannot create PNG writer");
    auto info=png_create_info_struct(png);
    if (!info || setjmp(png_jmpbuf(png))) {
        png_destroy_write_struct(&png,&info);
        throw std::runtime_error("Failed writing PNG");
    }
    png_init_io(png,out.get());
    png_set_IHDR(png,info,w,h,16,PNG_COLOR_TYPE_RGB,PNG_INTERLACE_NONE,
                 PNG_COMPRESSION_TYPE_DEFAULT,PNG_FILTER_TYPE_DEFAULT);
    png_set_sRGB(png,info,PNG_sRGB_INTENT_PERCEPTUAL);
    png_write_info(png,info);
    for (int y=0;y<h;++y) png_write_row(png,pixels.data()+6*size_t(y)*w);
    png_write_end(png,info);
    png_destroy_write_struct(&png,&info);
    if (std::fflush(out.get())) throw std::runtime_error("Cannot flush PNG");
}
}

int main(int argc,char **argv) try {
    if (argc!=3 || fs::path(argv[2]).extension()!=".png")
        throw std::invalid_argument("Usage: court_print input.exr|input.npy output.png");
    int width=0,height=0;
    std::unique_ptr<float,decltype(&std::free)> exr(nullptr,std::free);
    std::unique_ptr<studio::pixelio::Reader> raw;
    const auto ext=fs::path(argv[1]).extension();
    if (ext==".npy") {
        raw=std::make_unique<studio::pixelio::Reader>(argv[1]);
        width=int(raw->width); height=int(raw->height);
    } else if (ext==".exr") {
        float *rgba=nullptr;
        const char *error=nullptr;
        const int status=LoadEXR(&rgba,&width,&height,argv[1],&error);
        exr.reset(rgba);
        if (status!=TINYEXR_SUCCESS) {
            std::string why=error?error:"Cannot load EXR";
            if (error) FreeEXRErrorMessage(error);
            throw std::runtime_error(why);
        }
    } else throw std::invalid_argument("Expected .exr or .npy");
    if (width<1 || height<1 || size_t(width)*height>16777216)
        throw std::runtime_error("Expected an image up to 16 megapixels");
    std::vector<ABRGB> row(width);
    std::vector<unsigned char> buffer(size_t(width)*height*6);
    auto p=buffer.begin();
    for (int y=0;y<height;++y) {
        if (raw) raw->read(row.data(),width);
        else for (int x=0;x<width;++x) {
            auto q=exr.get()+4*(size_t(y)*width+x);
            row[x]={q[0],q[1],q[2]};
        }
        for (auto &rgb:row) for (double c:printColor(rgb)) {
            const auto v=std::lround(c*65535);
            *p++=static_cast<unsigned char>(v>>8);
            *p++=static_cast<unsigned char>(v&255);
        }
    }
    save(argv[2],width,height,buffer);
    std::cout<<width<<" x "<<height<<"  16-bit sRGB  "<<argv[2]<<"\n";
} catch (const std::exception &e) {
    std::cerr<<e.what()<<"\n";
    return 1;
}
