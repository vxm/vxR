#pragma once
#include "Scene.h"
#include <utility>

namespace studio {

enum class Tool { Select, Move, Rotate, Scale };
enum class Handle { None=-1, X, Y, Z, Center };
struct Point {
    double x=0, y=0;
    Point operator+(Point b) const { return {x+b.x,y+b.y}; }
    Point operator-(Point b) const { return {x-b.x,y-b.y}; }
    Point operator*(double s) const { return {x*s,y*s}; }
    double dot(Point b) const { return x*b.x+y*b.y; }
    double length() const { return std::hypot(x,y); }
};

// Drawing and picking share the same geometry, in logical viewport points (Y up).
struct Axis {
    bool visible=false;
    Point tip{}, label{};
    Point major{}, minor{};
    double unitsPerPoint=0;
    Point ring(double angle) const { return major*std::cos(angle)+minor*std::sin(angle); }
    double angle(Point p) const;
};

struct Gizmo {
    Tool tool=Tool::Select;
    Point center{};
    Axis axes[3];
    double radius=0;
    bool cylinder=false;
    Vec dx{},dy{};
    bool visible() const { return radius>0; }
    Handle hit(Point position) const;
    // x, y, width, height describe the actual letterboxed camera gate.
    static Gizmo project(const Item &item, Vec localCenter, const Camera &camera,
                         double x, double y, double width, double height, Tool tool);
};

struct Drag {
    Gizmo gizmo;
    Handle handle=Handle::None;
    Matrix initial, preview;
    Vec localCenter{};
    Point start{};
    double value=0, lastAngle=0, angleSum=0;
    bool active() const { return handle!=Handle::None; }
    void begin(const Gizmo &g, Handle h, Point p, const Matrix &model, Vec center);
    void update(Point position, bool snap);
};

// Cache one world-space pivot for the entire gesture. Each selected placement
// contributes its bounds center once, regardless of vertex count or mesh size.
struct Group {
    size_t count=0;
    bool uniformOnly=false;
    void add(const Item &obj, Vec localCenter);
    Vec pivot() const;
    Item widget() const;
    Matrix preview(const Item &obj, const Matrix &widgetPreview, Tool tool) const;
private:
    Vec sum{}, correction{};
};

using Fields = std::vector<std::pair<std::string,std::string>>;
// Convert the preview back into attributes supported by the selected vxR node.
Fields editsFor(const Node &node, const Matrix &preview, Tool tool);
Fields groupEditsFor(const Node &node, const Matrix &preview, Tool tool);
} // namespace studio
