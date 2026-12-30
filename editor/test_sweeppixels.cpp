#include "SweepPixels.h"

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

using studio::ABRGB;
using studio::SweepPixels;
namespace fs=std::filesystem;

namespace {
void check(bool ok,const char *reason) {
    if (!ok) throw std::runtime_error(reason);
}

template<class Error=std::runtime_error, class F>
void reject(F action) {
    try { action(); } catch (const Error &) { return; }
    throw std::runtime_error("Invalid sweep input accepted");
}

struct Fixture {
    fs::path dir=fs::temp_directory_path()/("vxr_sweep_"+std::to_string(std::random_device{}()));
    fs::path file=dir/"sweep.npy";
    Fixture() { check(fs::create_directory(dir),"Cannot create test folder"); }
    ~Fixture() {
        std::error_code ec;
        fs::remove(file,ec);
        fs::remove(dir,ec);
    }
};

// Sparse masters exercise a full UHD stride and validation across read blocks.
class Master {
    std::ofstream out;
    std::size_t width;
    bool reverse;
public:
    Master(const fs::path &file,std::size_t w,std::size_t h,bool swap=false)
        : out(file,std::ios::binary), width(w), reverse(swap) {
        const std::uint16_t one=1;
        const bool little=(*reinterpret_cast<const unsigned char *>(&one)!=0)!=swap;
        std::string bytes("\x93NUMPY\x01\x00\x76\x00",10);
        bytes+="{'descr': '";
        bytes+=little?'<':'>';
        bytes+="f8', 'fortran_order': False, 'shape': ("+std::to_string(h)+", "+std::to_string(w)+", 3), }";
        bytes.resize(127,' ');
        out<<bytes<<'\n';
        put(w-1,h-1,{});
    }

    void put(std::size_t x,std::size_t y,ABRGB rgb) {
        out.seekp(128+(y*width+x)*sizeof(ABRGB));
        for (double c:rgb) {
            char bytes[8];
            std::memcpy(bytes,&c,sizeof bytes);
            if (reverse) std::reverse(bytes,bytes+sizeof bytes);
            out.write(bytes,sizeof bytes);
        }
        check(bool(out),"Cannot write test NPY");
    }
};

void preview() {
    Fixture f;
    reject([&]{ (void)SweepPixels(f.file); });
    const double max=std::numeric_limits<double>::max(),tiny=1.e-280;
    {
        Master m(f.file,3,1,true);
        m.put(0,0,{max,1e30,-0.});
        m.put(1,0,{max,3,tiny});
        m.put(2,0,{max,-1e30,0});
    }
    const SweepPixels image(f.file);
    check(image.width()==3 && image.height()==1 && image.patchSize()==9,"Wrong small raster");
    check(image.pixel(1,0)==ABRGB{max,3,tiny} && std::signbit(image.pixel(0,0)[2]),
          "Non-native RGB64 changed range, sign or precision");
    const auto reference=studio::ABPixels::load(f.file,f.file);
    check(image.mean(0,0)==ABRGB{max,1,tiny/3} && image.mean(0,0)==reference.meanA(0,0),
          "Overflow or cancellation in patch mean");
    reject<std::out_of_range>([&]{ image.pixel(3,0); });
    reject<std::out_of_range>([&]{ image.mean(0,1); });
    check(image.pixel(2,0)==reference.a(2,0),"A bad coordinate invalidated the reader");
}

void uhd() {
    Fixture f;
    {
        Master m(f.file,3840,2160);
        m.put(0,0,{729,0,0});
        m.put(3839,2159,{0,784,0});
        m.put(1631,864,{2916,0,0}); // Outside the left edge.
        m.put(1632,864,{2916,0,0});
        m.put(1659,891,{0,2916,0});
        m.put(1685,917,{0,0,2916});
        m.put(1685,918,{0,0,2916}); // Outside the bottom edge.
    }
    const SweepPixels image(f.file);
    check(image.width()==3840 && image.height()==2160 && image.patchSize()==54,"Wrong UHD raster");
    check(image.mean(1659,891)==ABRGB{1,1,1},"UHD patch must span [x-27,x+27) on each axis");
    check(image.pixel(1659,891)==ABRGB{0,2916,0},"Wrong row order or stride");
    check(image.mean(0,0)==ABRGB{1,0,0} && image.mean(3839,2159)==ABRGB{0,1,0},
          "Clipped UHD patches lost their sample counts");
    fs::resize_file(f.file,128);
    reject([&]{ image.pixel(1659,891); });
    reject([&]{ (void)SweepPixels(f.file); });
}

void corrupt() {
    Fixture f;
    for (double bad:{std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()}) {
        {
            Master m(f.file,640,360);
            m.put(639,359,{0,0,bad});
        }
        reject([&]{ (void)SweepPixels(f.file); });
    }
    { Master m(f.file,640,360); }
    fs::resize_file(f.file,fs::file_size(f.file)+1);
    reject([&]{ (void)SweepPixels(f.file); });
}
} // namespace

int main() try {
    preview();
    uhd();
    corrupt();
    std::cout<<"RGB64 sweep probes passed\n";
    return 0;
} catch (const std::exception &e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
