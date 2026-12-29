#include "LiveFrame.h"

#include <fstream>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>

using studio::LiveFrame;
namespace fs=std::filesystem;

namespace {
void check(bool ok,const char *why) {
    if (!ok) throw std::runtime_error(why);
}

struct Temp {
    fs::path dir=fs::temp_directory_path()/("vxr_live_"+std::to_string(std::random_device{}()));
    fs::path path=dir/"A.vxlive";
    Temp() { check(fs::create_directory(dir),"Could not create test directory"); }
    ~Temp() {
        std::error_code ec;
        fs::remove(path,ec);
        fs::remove(dir,ec);
    }
    void save(const std::string &data) const {
        std::ofstream out(path,std::ios::binary);
        check(bool(out<<data),"Failed to write test snapshot");
    }
};

std::string snapshot(std::uint32_t w,std::uint32_t h,std::uint32_t pw,std::uint32_t ph,
                     std::uint64_t count,double mean=-.5,double peak=1024.125) {
    std::string raw="VXRLIVE1";
    auto put=[&](auto value){ raw.append(reinterpret_cast<const char *>(&value),sizeof value); };
    put(w); put(h); put(pw); put(ph); put(count);
    put(mean); put(peak); put(0.); put(0.);
    return raw;
}

void test() {
    Temp t;
    check(!LiveFrame::load(t.path,640,360),"Accepted missing frame");
    auto raw=snapshot(640,360,640,360,2);
    raw.resize(64+640*360*4,0);
    raw[64]=42;
    raw[67]=char(255);
    raw.back()=char(255); // A black pixel can be fully rendered.
    t.save(raw);
    const auto frame=LiveFrame::load(t.path,640,360);
    check(frame && frame->width==640 && frame->height==360 && frame->previewWidth==640 &&
          frame->previewHeight==360 && frame->completedPixels==2 && frame->meanY==-.5 &&
          frame->peakY==1024.125 && frame->rgba[0]==42 && frame->rgba[7]==0 &&
          frame->rgba.back()==255,"Incorrect coverage, color, orientation or unclipped luminance");
    check(!LiveFrame::load(t.path,3840,2160),"Accepted a snapshot from another resolution");

    auto uhd=snapshot(3840,2160,960,540,3840*2160);
    uhd.resize(64+960*540*4,char(255));
    t.save(uhd);
    const auto full=LiveFrame::load(t.path,3840,2160);
    check(full && full->completedPixels==3840*2160 && full->previewWidth==960 &&
          full->previewHeight==540 && full->rgba.size()==960*540*4,"Missing valid boxed UHD frame");

    const std::string black(4,char(0));
    const std::string white(4,char(255));
    const auto valid=snapshot(2,1,2,1,1)+white+black;
    auto reject=[&](const std::string &bytes) {
        t.save(bytes);
        check(!LiveFrame::load(t.path,2,1),"Accepted malformed snapshot");
    };
    reject(valid.substr(0,63));
    reject(valid.substr(0,valid.size()-1));
    reject(valid+"!");
    reject("x"+valid.substr(1));
    reject(snapshot(2,1,UINT32_MAX,UINT32_MAX,1));
    reject(snapshot(2,1,2,1,3)+white+white);
    reject(snapshot(2,1,2,1,1,std::numeric_limits<double>::quiet_NaN())+white+black);
    reject(snapshot(2,1,2,1,1,0,std::numeric_limits<double>::infinity())+white+black);
    reject(snapshot(2,1,2,1,1)+white+white);
    reject(snapshot(2,1,2,1,1)+black+black);
    for (auto index:{48,56,68,71}) {
        auto corrupt=valid;
        corrupt[index]=1;
        reject(corrupt);
    }
}
} // namespace

int main() {
    try { test(); }
    catch (const std::exception &error) { std::cerr<<error.what()<<'\n'; return 1; }
}
