// Read the two unfiltered Gold in Sand masters, keeping just one row in
// memory while measuring them. See scenes/brutalist/gold-focus.md.
#include "PixelIO.h"
#include "ABDisplay.h"
#include "TripletLens.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <vector>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

namespace {
namespace fs = std::filesystem;
using studio::pixelio::Sum;
using vxCore::TripletLens;
constexpr int width=3840, height=2160, cw=816, ch=612;
constexpr double back=1.35, gate=145, expansion=1.4;
constexpr double distance[]={5.7911783512948025+back,13.965566921245248+back};
constexpr const char *names[]={"juno","venus"};
struct Point { double x,y; };
constexpr Point marks[]={{113.5,250.5},{379.5,111.5}};

TripletLens camera(double focus) {
    TripletLens::Settings s;
    s.specialty="anamorphic";
    s.anamorphicScale=5;
    s.sensorWidth=gate;
    s.mmPerUnit=1000;
    s.blades=7;
    s.stopDiameter=17.5;
    s.rotation=12;
    s.bladeCurvature=.8;
    s.exposure=360;
    return TripletLens(s,focus);
}

// Reconstruct the world-space hit from Studio's original first-order pick.
// The new eye moved back along the axis, leaving transverse coordinates intact.
Point mark(int i) {
    TripletLens::Settings s;
    s.lensFile="data/lenses/court-178i.lens";
    s.mmPerUnit=1000;
    s.stopZ=22.16;
    const double field=TripletLens(s,14.425244761303732).fieldScale();
    const double unit=(distance[i]-back)*1000*204/(640*field);
    return {(320-marks[i].x)*unit,(180-marks[i].y)*unit};
}

// Solve for the centroid of the pupil bundle hitting a mark at axial
// depth z. Estimate the local Jacobian to convert blur into display pixels.
Point locate(const TripletLens &lens,int target) {
    const auto m=mark(target);
    const double z=1000*distance[target];
    const double pitch=gate/width;
    auto spread=[&](Point film, int n, Point* rms=nullptr) {
        Sum w,x,y,xx,yy;
        for (int i=0;i<n;++i) {
            const auto r=lens.trace(film.x*pitch,film.y*pitch*expansion,
                                    std::fmod((i+.5)*.61803398874989485,1.),(i+.5)/n);
            if (!r.weight) continue;
            const auto p=r.origin+r.direction*((z-r.origin.z())/r.direction.z());
            const double u=p.x()-m.x,v=p.y()-m.y;
            w.add(r.weight); x.add(r.weight*u); y.add(r.weight*v);
            xx.add(r.weight*u*u); yy.add(r.weight*v*v);
        }
        if (!(w.value()>0)) throw std::runtime_error("No rays reached the target");
        const Point c{x.value()/w.value(),y.value()/w.value()};
        if (rms) *rms={std::sqrt(std::max(0.,xx.value()/w.value()-c.x*c.x)),
                       std::sqrt(std::max(0.,yy.value()/w.value()-c.y*c.y))};
        return c;
    };
    const double scale=-lens.fieldScale()/(z*pitch*expansion);
    Point film{m.x*scale,m.y*scale};
    for (int i=0;i<6;++i) {
        const auto delta=spread(film,4096);
        film.x-=scale*delta.x; film.y-=scale*delta.y;
    }
    Point rms;
    const auto residual=spread(film,131072,&rms);
    const double dx=(spread({film.x+1,film.y},4096).x-spread({film.x-1,film.y},4096).x)/2;
    const double dy=(spread({film.x,film.y+1},4096).y-spread({film.x,film.y-1},4096).y)/2;
    if (!(std::hypot(residual.x/dx,residual.y/dy)<.1)) throw std::runtime_error("Missed mark");
    Point pixel{width*.5+film.x,height*.5+film.y};
    std::cout<<"  "<<names[target]<<" at "<<pixel.x<<","<<pixel.y
             <<"  RMS X/Y (approx px) "<<rms.x/std::abs(dx)<<" "<<rms.y/std::abs(dy)<<"\n";
    return pixel;
}

using Bytes=std::vector<unsigned char>;
void write(const fs::path &file,int w,int h,const Bytes &rgb) {
    if (!stbi_write_png(file.string().c_str(),w,h,3,rgb.data(),3*w))
        throw std::runtime_error("Cannot write "+file.string());
}

void inspect(const fs::path &dir,int frame,const Point *centres,Bytes &crops) {
    const std::string name=names[frame];
    studio::pixelio::Reader input(dir/(name+"-4k.npy"));
    if (input.width!=width || input.height!=height) throw std::runtime_error("Expected 3840 x 2160");
    std::vector<studio::ABRGB> row(width);
    Bytes display(width*height*3);
    Sum ysum;
    double peak=0;
    int px=0,py=0;
    for (int y=0;y<height;++y) {
        input.read(row.data(),width); // checks finiteness before display mapping
        for (int x=0;x<width;++x) {
            const auto rgb=studio::displayRGB(row[x],{});
            const double Y=studio::luminance(row[x]);
            if (Y>peak) { peak=Y; px=x; py=y; }
            ysum.add(Y);
            std::copy(rgb.begin(),rgb.end(),display.begin()+3*(y*width+x));
        }
    }
    if (!(peak>0)) throw std::runtime_error("Empty frame");
    std::cout<<name<<"  mean Y "<<ysum.value()/(width*height)<<"  peak Y "<<peak<<" at "<<px<<","<<py<<"\n";
    write(dir/(name+"-raw.png"),width,height,display);
    for (int target=0;target<2;++target) {
        // Centre each crop independently without resampling the image.
        const int left=std::lround(centres[target].x)-cw/2;
        const int top=std::lround(centres[target].y)-ch/2;
        if (left<0 || left+cw>width || top<0 || top+ch>height)
            throw std::runtime_error("Crop outside gate");
        for (int y=0;y<ch;++y) {
            const auto src=display.begin()+3*((top+y)*width+left);
            const auto dst=crops.begin()+3*((target*ch+y)*2*cw+frame*cw);
            std::copy_n(src,3*cw,dst);
        }
    }
}
}

int main(int argc,char **argv) try {
    if (argc>2) throw std::invalid_argument("Usage: gold_focus_review [master-directory]");
    std::cout<<std::setprecision(12);
    Bytes crops(2*cw*2*ch*3);
    for (int frame=0;frame<2;++frame) {
        const auto lens=camera(distance[frame]);
        std::cout<<names[frame]<<"  film distance mm "<<lens.sensorDistance()<<"  field mm "<<lens.fieldScale()<<"\n";
        Point centres[]={locate(lens,0),locate(lens,1)};
        if (argc==2) inspect(argv[1],frame,centres,crops);
    }
    if (argc==2) write(fs::path(argv[1])/"raw-details.png",2*cw,2*ch,crops);
} catch (const std::exception &e) {
    std::cerr<<e.what()<<"\n";
    return 1;
}
