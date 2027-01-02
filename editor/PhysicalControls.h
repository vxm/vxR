#pragma once
#include "Scene.h"

namespace studio {

struct Control {
    std::string group,key,label,value;
    double low=0, high=0; // Slider bounds. Exact values use the adjacent text field.
    std::vector<std::string> choices;
};
struct PhysicalControls {
    std::size_t index;
    std::string title,detail;
    std::vector<Control> fields;
    bool pick=false,localCopy=false;
};

std::size_t activeCamera(const Document &);
PhysicalControls cameraControls(const Document &);
PhysicalControls materialControls(const Document &,const std::vector<std::size_t> &selection);
// A control edits one numeric value or one choice from its own list.
// The value is scene syntax, with quotes around enumerated string values.
bool editPhysical(Document &,std::size_t index,const std::string &key,const std::string &value,
                  const std::filesystem::path &directory);
bool focusSurface(Document &,Vec world,const std::filesystem::path &directory);

} // namespace studio
