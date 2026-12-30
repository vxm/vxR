#include "SweepView.h"
#include <iostream>
#include <limits>
#include <stdexcept>

using studio::SweepView;
using Point=SweepView::Point;
using Rect=SweepView::Rect;

void check(bool ok,const char *message) {
    if (!ok) throw std::runtime_error(message);
}
bool near(double a,double b) { return std::abs(a-b)<1e-8; }
Point middle(Rect rect) { return {rect.x+rect.width*.5,rect.y+rect.height*.5}; }

int main() {
    SweepView v;
    std::size_t index,x,y;
    check(!v.ready() && !v.pixel({0,0},index,x,y),"empty sheet accepted a pixel");
    v.image(3840,2160);
    for (std::size_t n=3;n<=16;++n) {
        v.resize(1367,759,n);
        check(v.ready() && v.columns()*v.rows()>=n,"bad grid shape");
        for (std::size_t i=0;i<n;++i) {
            const auto t=v.tile(i), p=v.pane(i);
            check(t.x>=0 && t.y>=0 && t.x+t.width<=1367 && t.y+t.height<=759,"tile out of bounds");
            check(v.hit(middle(t))==int(i),"wrong tile index");
            check(p.y-t.y==SweepView::header && t.y+t.height-p.y-p.height==SweepView::footer,
                  "caption or readout intrudes on image");
            check(v.hit({t.x+t.width,t.y})==-1 && v.hit({t.x,t.y+t.height})==-1,"gutter accepted");
        }
        if (n%v.columns()) {
            auto last=middle(v.tile(n-1));
            last.x+=v.tile(0).width+SweepView::gap;
            check(v.hit(last)==-1,"unused cell accepted");
        }
    }

    v.resize(1304,544,8);
    check(v.columns()==4 && v.rows()==2 && near(v.scale(),1./12),"seven-step layout");
    const auto p=v.pane(7);
    check(p.width==320 && p.height==200 && near(v.frame(7).y,p.y+10),"unexpected letterbox");
    check(!v.pixel({p.x,p.y+5},index,x,y),"letterbox accepted");
    v.zoomAt(1,{p.x,p.y-1});
    check(near(v.scale(),1./12),"zoom on title");
    auto cursor=middle(p);
    cursor.x+=17;
    cursor.y-=12;
    auto source=[&]() {
        const auto r=v.frame(7);
        return Point{(cursor.x-r.x)/v.scale(),(cursor.y-r.y)/v.scale()};
    };
    const auto anchor=source();
    v.zoomAt(.31,cursor);
    check(near(source().x,anchor.x) && near(source().y,anchor.y),"cursor zoom drift");
    v.pan(30,-55);
    check(near(source().x,anchor.x-30/.31) && near(source().y,anchor.y+55/.31),"pan drift");
    for (std::size_t i=0;i<8;++i) {
        const auto pane=v.pane(i);
        Point point{pane.x+(cursor.x-p.x),pane.y+(cursor.y-p.y)};
        check(v.pixel(point,index,x,y) && index==i && x==std::size_t(source().x) &&
              y==std::size_t(source().y),"pan or zoom lost registration");
        check(!v.pixel({pane.x,pane.y-1},index,x,y) &&
              !v.pixel({pane.x,pane.y+pane.height},index,x,y),"oversized image hit outside clip");
    }
    v.zoom(1);
    v.pan(1e6,1e6);
    check(v.pixel({p.x,p.y},index,x,y) && index==7 && x==0 && y==0,"top left pan limit");
    v.pan(-1e6,-1e6);
    check(v.pixel({p.x+p.width-.5,p.y+p.height-.5},index,x,y) &&
          x==3839 && y==2159,"bottom right pan limit");
    v.focus({1659,891});
    v.image(3840,2160); // Another tile completed.
    v.resize(1384,624,8);
    check(v.scale()==1 && v.pixel(middle(v.pane(1)),index,x,y) &&
          x==1659 && y==891,"lost detail on reload or resize");
    v.zoom(128);
    check(v.scale()==16,"zoom limit");
    v.fit();
    v.image(640,360);
    check(near(v.scale(),340./640),"preview fit");
    v.resize(10,10,8);
    check(!v.ready() && v.hit({0,0})==-1,"tiny layout");
    v.resize(1304,544,8);
    check(near(v.scale(),.5) && !v.pixel({std::numeric_limits<double>::quiet_NaN(),50},index,x,y),
          "bad resize or invalid point");
    std::cout<<"Sweep view tests passed\n";
}
