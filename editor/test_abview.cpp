#include "ABViewTransform.h"
#include <iostream>
#include <stdexcept>

using studio::ABViewTransform;

void check(bool value,const char *message) {
    if (!value) throw std::runtime_error(message);
}
bool near(double a,double b) { return std::abs(a-b)<1e-8; }

int main() {
    ABViewTransform t;
    std::size_t x=0,y=0;
    check(!t.pixel({0,0},x,y),"empty view accepted a pixel");
    t.resize(720,364);
    t.image(640,360);
    check(near(t.scale(),1) && !t.pixel({20,5},x,y),"preview letterbox");
    check(t.pixel({40,2},x,y) && x==0 && y==0,"preview origin");
    check(t.pixel({679.9,361.9},x,y) && x==639 && y==359,"preview last pixel");
    t.image(3840,2160);
    check(near(t.scale(),364./2160) && near(t.frame().height,364),"fit 4K");
    check(t.pixel(t.middle(),x,y) && x==1920 && y==1080,"4K center");
    const auto anchor=ABViewTransform::Point{249,222};
    const auto q=t.source(anchor);
    t.zoomAt(.55,anchor);
    check(near(t.source(anchor).x,q.x) && near(t.source(anchor).y,q.y),"wheel anchor drift");
    t.zoomAt(1,t.middle());
    const auto before=t.frame();
    t.pan(30,-55);
    check(near(t.frame().x,before.x+30) && near(t.frame().y,before.y-55),"wrong pan displacement");
    t.image(3840,2160); // B arrives while inspecting the A image.
    check(near(t.frame().x,before.x+30) && near(t.scale(),1),"same-size reload reset view");
    t.pan(1e6,1e6);
    check(t.pixel({0,0},x,y) && x==0 && y==0,"top left clamp");
    t.pan(-1e6,-1e6);
    check(t.pixel({719.9,363.9},x,y) && x==3839 && y==2159,"bottom right clamp");
    check(!t.pixel({720,100},x,y) && !t.pixel({20,-1},x,y),"outside viewport");
    t.focus({1659,891});
    check(t.pixel(t.middle(),x,y) && x==1659 && y==891,"patch navigation");
    t.resize(1024,720);
    check(t.pixel(t.middle(),x,y) && x==1659 && y==891,"resize lost detail center");
    t.zoomAt(999,t.middle());
    check(t.scale()==16 && t.pixel(t.middle(),x,y) && x==1659 && y==891,"excess zoom");
    t.zoomAt(.001,t.middle());
    check(near(t.scale(),1024./3840) && !t.pixel({0,30},x,y),"zoom below fit");
    t.resize(720,364);
    check(near(t.scale(),364./2160),"fit did not follow resize");
    t.focus({2500,1000});
    check(t.scale()==1,"jump to patch must allow pixel inspection");
    t.resize(721,364,true);
    check(t.paneWidth()==356 && t.rightX()==365 && t.scale()==1,"odd pair layout");
    auto matched=[&] {
        std::size_t bx,by;
        return t.pixel(t.inPane({120,180}),x,y) && t.pixel(t.inPane({485,180}),bx,by) && x==bx && y==by;
    };
    check(matched() && t.pixel(t.middle(),x,y) && x==2500 && y==1000,"pair center changed");
    check(!t.pixel(t.inPane({360,120}),x,y),"gutter selected a pixel");
    t.zoomAt(2,t.inPane({485,180}));
    t.pan(19,11);
    check(matched(),"pair lost synchronization after right-hand zoom and pan");
    t.resize(720,364,false);
    check(t.scale()==2 && t.rightX()==0,"return to wipe lost detail zoom");
    t.image(640,360);
    check(near(t.frame().x,40) && near(t.frame().y,2),"resolution change lost fit");
    std::cout << "Comparison view tests passed\n";
}
