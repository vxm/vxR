#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace studio {

// Common to A, B, the signed image, measurements and the wipe. Coordinates
// start at the top left, excluding the fixed legend and patch readout strips.
class ABViewTransform {
public:
    struct Point { double x, y; };
    struct Rect { double x, y, width, height; };

    void image(std::size_t w, std::size_t h) {
        if (w == width_ && h == height_) return;
        width_ = w;
        height_ = h;
        fit();
    }

    void resize(double width, double height, bool pair=false) {
        // Keep both panes pixel-aligned, including at odd window widths.
        viewW_ = std::max(0., pair ? std::floor((width-8)*.5) : width);
        rightX_ = pair ? width-viewW_ : 0;
        viewH_ = std::max(0., height);
        if (ready()) {
            if (zoom_ < fitScale()) fit();
            else constrain();
        }
    }

    bool ready() const { return width_ && height_ && viewW_ > 0 && viewH_ > 0; }
    double paneWidth() const { return viewW_; }
    double rightX() const { return rightX_; }
    Point inPane(Point p) const {
        if (rightX_ > 0 && p.x >= rightX_) p.x -= rightX_;
        return p;
    }
    Point middle() const { return {viewW_ / 2, viewH_ / 2}; }
    double scale() const { return zoom_ > 0 ? zoom_ : fitScale(); }

    void fit() {
        center_ = {width_ * .5, height_ * .5};
        zoom_ = 0;
    }

    Rect frame() const {
        const auto s = scale();
        return {origin(center_.x,viewW_,s), origin(center_.y,viewH_,s), width_*s, height_*s};
    }

    Point source(Point p) const {
        const auto r = frame();
        return {(p.x-r.x)/scale(), (p.y-r.y)/scale()};
    }

    bool pixel(Point p, std::size_t &x, std::size_t &y) const {
        if (!ready() || p.x < 0 || p.y < 0 || p.x >= viewW_ || p.y >= viewH_) return false;
        const auto q = source(p);
        if (!(q.x >= 0 && q.y >= 0 && q.x < width_ && q.y < height_)) return false;
        x = std::size_t(q.x);
        y = std::size_t(q.y);
        return true;
    }

    // Keep the point beneath the pointer fixed until an edge prevents it.
    void zoomAt(double desired, Point anchor) {
        if (!ready() || !std::isfinite(desired)) return;
        if (desired < fitScale()) { fit(); return; }
        const auto q = source(anchor);
        zoom_ = std::min(desired, 16.);
        center_ = {q.x+(viewW_*.5-anchor.x)/zoom_, q.y+(viewH_*.5-anchor.y)/zoom_};
        constrain();
    }

    void pan(double dx, double dy) {
        if (zoom_ <= 0) return;
        center_.x -= dx/zoom_;
        center_.y -= dy/zoom_;
        constrain();
    }

    void focus(Point sourcePoint) {
        if (!ready()) return;
        zoom_ = std::max(1., scale());
        center_ = sourcePoint;
        constrain();
    }

private:
    std::size_t width_ = 0, height_ = 0;
    double viewW_ = 0, viewH_ = 0, zoom_ = 0, rightX_ = 0;
    Point center_{0,0};

    double fitScale() const {
        return ready() ? std::min({1.,viewW_/width_,viewH_/height_}) : 1.;
    }

    static double origin(double center, double extent, double scale) {
        const double start = extent*.5-center*scale;
        // Integer zoom uses whole point boundaries for crisp pixel inspection.
        return scale == std::floor(scale) ? std::round(start) : start;
    }

    void constrain() {
        const double dx = std::min(width_*.5, viewW_*.5/scale());
        const double dy = std::min(height_*.5, viewH_*.5/scale());
        center_.x = std::clamp(center_.x, dx, width_-dx);
        center_.y = std::clamp(center_.y, dy, height_-dy);
    }
};
} // namespace studio
