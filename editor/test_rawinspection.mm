#import "ABCanvas.h"
#import "StudioIO.h"
#include <iostream>
#include <iomanip>

using namespace studio;
namespace fs=std::filesystem;
namespace {
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while(0)

void fixture(const fs::path &path,ABRGB bright) {
    const ABRGB values[6]={{.1,.2,.3},{0,0,0},{.001,0,0},{0,0,.2},bright,{-.1,.2,.5}};
    std::string header="{'descr': '<f8', 'fortran_order': False, 'shape': (2, 3, 3), }";
    header.append((64-(header.size()+11)%64)%64,' ');
    header+='\n';
    std::string bytes("\x93NUMPY\x01\x00",8);
    bytes+=char(header.size()); bytes+=char(0);
    bytes+=header;
    bytes.append(reinterpret_cast<const char *>(values),sizeof values);
    writeFile(path,bytes);
}
void checkBitmap(NSBitmapImageRep *rep,NSPoint peak,ABRGB rgb,ABDisplay display) {
    auto p=rep.bitmapData+size_t(peak.y)*rep.bytesPerRow+size_t(peak.x)*3;
    const auto expected=displayRGB(rgb,display);
    CHECK(std::equal(expected.begin(),expected.end(),p));
}
void check(NSString *a,NSString *b,bool synthetic) {
    std::atomic_bool stop{false};
    auto raw=[ABCanvas rawA:a b:b reuse:nil display:ABDisplay{} cancel:stop];
    CHECK(raw && raw->a && raw->b && raw->delta);
    const auto &pixels=*raw->pixels;
    CHECK(pixels.width==size_t(raw->a.pixelsWide) && pixels.height==size_t(raw->b.pixelsHigh));
    const auto p=raw->peakA, q=raw->peakB;
    if (synthetic) {
        CHECK(p.x==1 && p.y==1 && q.x==1 && q.y==1);
        CHECK(pixels.width==3 && pixels.height==2);
        CHECK(raw->a.bytesPerRow>=9);
        auto single=[ABCanvas rawA:a b:a reuse:nil display:ABDisplay{} cancel:stop];
        CHECK(single->a && !single->b && !single->delta && single->pixels->identical);
    }
    const auto before=pixels.a(p.x,p.y),after=pixels.b(q.x,q.y);
    checkBitmap(raw->a,p,before,{});
    checkBitmap(raw->b,q,after,{});
    const ABDisplay display{-15.,ABChannel::Y};
    auto adjusted=[ABCanvas rawA:a b:b reuse:raw display:display cancel:stop];
    CHECK(adjusted && adjusted->pixels==raw->pixels && adjusted->delta==raw->delta);
    CHECK(NSEqualPoints(p,adjusted->peakA) && NSEqualPoints(q,adjusted->peakB));
    checkBitmap(adjusted->a,p,before,display);
    checkBitmap(adjusted->b,q,after,display);
    stop=true;
    CHECK(![ABCanvas rawA:a b:b reuse:raw display:display cancel:stop]);
    std::cout<<std::setprecision(12)<<pixels.width<<'x'<<pixels.height<<" RMSE "<<pixels.rmse
        <<" peak A ("<<p.x<<","<<p.y<<") Y "<<luminance(before)
        <<" peak B ("<<q.x<<","<<q.y<<") Y "<<luminance(after)<<'\n';
}
}
int main(int argc,char **argv) {
    @autoreleasepool {
        try {
            if (argc==3) check(ns(argv[1]),ns(argv[2]),false);
            else {
                const auto folder=fs::temp_directory_path()/str(NSUUID.UUID.UUIDString);
                CHECK(fs::create_directory(folder));
                fixture(folder/"a.npy",{3,2,1});
                fixture(folder/"b.npy",{4,5,6});
                check(ns((folder/"a.npy").string()),ns((folder/"b.npy").string()),true);
                fs::remove(folder/"a.npy"); fs::remove(folder/"b.npy"); fs::remove(folder);
            }
        } catch(const std::exception &e) {
            std::cerr<<e.what()<<'\n'; return 1;
        }
    }
}
