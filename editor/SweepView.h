#pragma once

#include "ABViewTransform.h"

namespace studio {

// A and the ordered B variants share one image transform. Each tile adds
// only an integer translation so the sampled coordinates stay registered.
// All positions use the top left of the contact sheet as their origin.
class SweepView {
public:
    using Point=ABViewTransform::Point;
    using Rect=ABViewTransform::Rect;
    static constexpr double gap=8, header=26, footer=42;

    void image(std::size_t width,std::size_t height) { view_.image(width,height); }

    void resize(double width,double height,std::size_t count) {
        count_=columns_=rows_=0;
        if (count<3 || count>16 || !std::isfinite(width) || !std::isfinite(height)) return;
        // Keep the default seven-step sweep in two rows of four. Square
        // sets of four and nine use all their cells.
        const std::size_t cols=count==4?2:(count<=6 || count==9)?3:4;
        const auto rows=(count+cols-1)/cols;
        tileW_=std::floor((width-gap*(cols-1))/cols);
        tileH_=std::floor((height-gap*(rows-1))/rows);
        if (tileW_<1 || tileH_<=header+footer) return;
        count_=count;
        columns_=cols;
        rows_=rows;
        origin_={std::floor((width-tileW_*cols-gap*(cols-1))/2),
                 std::floor((height-tileH_*rows-gap*(rows-1))/2)};
        view_.resize(tileW_,tileH_-header-footer);
    }

    bool ready() const { return count_ && view_.ready(); }
    std::size_t columns() const { return columns_; }
    std::size_t rows() const { return rows_; }
    double scale() const { return view_.scale(); }

    Rect tile(std::size_t index) const {
        if (index>=count_) return {};
        return {origin_.x+(index%columns_)*(tileW_+gap),
                origin_.y+(index/columns_)*(tileH_+gap),tileW_,tileH_};
    }
    Rect pane(std::size_t index) const {
        if (index>=count_) return {};
        const auto t=tile(index);
        return {t.x,t.y+header,t.width,t.height-header-footer};
    }
    Rect frame(std::size_t index) const {
        if (!ready() || index>=count_) return {};
        const auto p=pane(index), r=view_.frame();
        return {p.x+r.x,p.y+r.y,r.width,r.height};
    }

    // Tile hits include labels. Pixel hits exclude the labels, gutters
    // and any letterbox space, even if zoom places an image under them.
    int hit(Point point) const {
        for (std::size_t i=0;i<count_;++i) {
            const auto t=tile(i);
            if (point.x>=t.x && point.x<t.x+t.width &&
                point.y>=t.y && point.y<t.y+t.height) return int(i);
        }
        return -1;
    }
    bool pixel(Point point,std::size_t &index,std::size_t &x,std::size_t &y) const {
        const int i=hit(point);
        if (i<0) return false;
        const auto p=pane(i);
        if (!view_.pixel({point.x-p.x,point.y-p.y},x,y)) return false;
        index=std::size_t(i);
        return true;
    }

    void fit() { view_.fit(); }
    void zoom(double scale) { if (ready()) view_.zoomAt(scale,view_.middle()); }
    void zoomAt(double scale,Point cursor) {
        std::size_t i,x,y;
        if (!pixel(cursor,i,x,y)) return;
        const auto p=pane(i);
        view_.zoomAt(scale,{cursor.x-p.x,cursor.y-p.y});
    }
    void pan(double dx,double dy) {
        if (ready() && std::isfinite(dx) && std::isfinite(dy)) view_.pan(dx,dy);
    }
    void focus(Point source) {
        if (ready() && std::isfinite(source.x) && std::isfinite(source.y)) view_.focus(source);
    }

private:
    ABViewTransform view_;
    std::size_t count_=0, columns_=0, rows_=0;
    double tileW_=0, tileH_=0;
    Point origin_{};
};

} // namespace studio
