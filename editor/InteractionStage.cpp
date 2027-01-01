#include "InteractionStage.h"
#include "Scene.h"

#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace studio {
namespace {

constexpr Vec porcelain{228,220,202}, midnight{8,20,33}, gold{236,171,69};
constexpr Vec up{0, 1, 0};

Vec head(const StageSeat &seat) { return {seat.x, stageEyeY, seat.z}; }

std::ostream &operator<<(std::ostream &out, Vec v) {
    return out << v.x << ' ' << v.y << ' ' << v.z;
}

// Decode the sRGB interface palette once. Keep the linear scene coefficients
// in double precision, in the renderer's 0..255 input convention.
Vec pigment(unsigned rgb) {
    auto channel = [](unsigned value) {
        const double x = (value & 255) / 255.;
        return 255 * (x <= .04045 ? x / 12.92 : std::pow((x + .055) / 1.055, 2.4));
    };
    return {channel(rgb >> 16), channel(rgb >> 8), channel(rgb)};
}

struct StageWriter {
    std::ostringstream out;
    std::vector<std::pair<std::string, std::vector<std::size_t>>> groups;
    std::size_t count = 0;

    std::ostream &node(const std::string &name, const char *type) {
        ++count;
        return out << "\nnode\n{\nname = \"" << name << "\"\ntype = \"" << type << "\"\nactive = \"true\"\n";
    }

    void group(const std::string &name, std::size_t first) {
        groups.emplace_back().first = name;
        for (auto n = first; n < count; ++n) groups.back().second.push_back(n);
    }

    void surface(const char *shader, Vec rgb) {
        out << "    shader = \"" << shader << "\"\n    color = "
            << rgb << "\n}\n";
    }

    void place(Vec p) {
        out << "    transform = [1 0 0 0 0 1 0 0 0 0 1 0 " << p << " 1]\n";
    }

    void ball(const std::string &name, Vec p, double r, Vec rgb, const char *shader = "glaze") {
        node(name, "vxSphere");
        place(p);
        out << "    radius = " << r << '\n';
        surface(shader, rgb);
    }

    void drum(const std::string &name, Vec base, double top, double r, double bevel,
              Vec rgb, const char *shader = "glaze") {
        node(name, "vxCylinder");
        place({base.x, (base.y + top) / 2, base.z});
        out << "    radius = " << r << "\n    height = " << top - base.y
            << "\n    bevelRadius = " << bevel << '\n';
        surface(shader, rgb);
    }

    void camera(const StageSeat *observer, const StageSeat *speaker) {
        const Vec eye = observer ? head(*observer) : Vec{-2.95, 4.1, 3.95};
        Vec target{0, 1.043, 0};
        if (observer) target = speaker && speaker != observer ? head(*speaker) : Vec{0, stageEyeY, 0};
        Camera camera;
        camera.forward = (target - eye).unit({0, 0, 1});
        camera.distance = (target - eye).length();
        if (!(camera.distance > 0)) throw std::invalid_argument("Meeting camera has no sight line.");
        camera.pivot = target;
        // Across the long axis include both side seats. For a short or
        // diagonal sight line frame the speaker without clipping neighbours.
        const double tanX = observer ? (camera.distance > 2.4 ? 1.07 : .79) : .41;
        node("persp", "vxCamera")
            << "    transform = " << camera.placement().str()
            << "\n    focusDistance = " << camera.distance << "\n    thinLens = 1\n    lensSize = 0\n"
            << "    horizontalAperture = " << 2 * std::atan(tanX * 9 / 16)
            << "\n    verticalAperture = " << 2 * std::atan(tanX)
            << "\n    focalLength = 1\n    pixelFilter = \"box\"\n    pixelRadius = 1\n}\n";
    }

    void room() {
        node("glaze", "vxShader")
            << "    brdf = \"ggx\"\n    roughness = 0.26\n    ior = 1.49\n"
               "    roughnessVariation = 0.06\n    roughnessScale = 0.014\n}\n";
        node("metal", "vxShader")
            << "    brdf = \"ggx\"\n    roughness = 0.26\n    conductor = \"gold\"\n}\n";
        node("stone", "vxShader")
            << "    brdf = \"ggx\"\n    roughness = 0.47\n    albedoVariation = 0.18\n"
               "    albedoScale = 0.23\n    bumpStrength = 0.027\n    bumpScale = 0.014\n}\n";
        node("floor", "vxPlane")
            << "    planeType = \"Y\"\n    x = 0\n    y = 0\n    z = 0\n"
               "    pointA = 0 0 0\n    pointB = 1 0 0\n    pointC = 0 0 1\n";
        surface("stone", {13,19,25});
        int n = 0;
        for (Vec p : {Vec{-5,0,0}, Vec{5,0,0}, Vec{0,0,5}, Vec{0,0,-5}}) {
            node("wall_" + std::to_string(++n), "vxPlane")
                << "    planeType = \"free\"\n    x = 0\n    y = 0\n    z = 0\n    pointA = " << p
                << "\n    pointB = " << p + up << "\n    pointC = " << p + up.cross(p) << '\n';
            surface("stone", {17,39,51});
            for (int j = -4; j <= 4; ++j) {
                const Vec q = p * .965 + up.cross(p) * (j*.041 + .485);
                const std::string id = "slat_" + std::to_string(n) + "_" + std::to_string(j+4);
                drum(id, q, 4.8, .068, .005, {53,32,14}, "glaze");
            }
        }
        node("window", "vxAreaLight");
        place({-3.7, 5.25, -2.25});
        out << "    minX = -0.50\n    maxX = 0.50\n    minY = -1.65\n    maxY = 1.65\n"
               "    temperature = 4800\n    intensity = 65\n    samples = 2\n    castShadows = \"true\"\n}\n";
        node("skylight", "vxAreaLight");
        place({3.32, 5.4, 2.7});
        out << "    minX = -1.65\n    maxX = 1.65\n    minY = -1.5\n    maxY = 1.5\n"
               "    temperature = 9600\n    intensity = 12.5\n    samples = 2\n    castShadows = \"true\"\n}\n";
    }

    void table() {
        const auto first = count;
        drum("foot", {}, .09, .48, .024, midnight, "stone");
        drum("stem", {0,.09,0}, .67, .24, .018, midnight);
        drum("rim", {0,.67,0}, .70, .87, .012, gold, "metal");
        drum("table", {0,.70,0}, .785, .875, .029, midnight, "stone");
        drum("inlay", {0,.785,0}, .788, .797, .001, gold, "metal");
        drum("slab", {0,.788,0}, stageScreenBottom, .787, .0008, {9,25,24}, "glaze");
        group("Round table", first);
    }

    void divider(double top) {
        // vxGrid is cubic. Trim a 99 cm cube on the 1 cm cell boundaries
        // to match the visibility test's 92 x 99 x 7 cm slab exactly.
        const double side = stageScreenTop - stageScreenBottom;
        const double y = (stageScreenTop + stageScreenBottom) / 2;
        node("screen", "vxGrid");
        place({.005,y,0}); // Even number of cells across, odd in depth.
        out << "    size = " << side << "\n    resolution = 99\n    fill = \"box\"\n"
               "    palette = 15\n    studs = 0\n    bevelRadius = 0\n";
        surface("stone", {21,85,98});
        if (top<stageScreenTop) {
            node("trim_height", "vxGridCut")
                << "    grid = \"screen\"\n    center = " << Vec{0,top+.5,0}
                << "\n    radii = 100 0.5 100\n}\n";
        }
        for (int sign : {-1,1}) {
            // The long axes keep surface sag below half a cell across the whole cut.
            const std::string suffix = sign == 1 ? "_plus" : "_minus";
            node("trim_x" + suffix, "vxGridCut")
                << "    grid = \"screen\"\n    center = " << Vec{sign*(stageScreenHalfWidth+.5),y,0}
                << "\n    radii = 0.5 100 100\n}\n";
            node("trim_z" + suffix, "vxGridCut")
                << "    grid = \"screen\"\n    center = " << Vec{0,y,sign*(stageScreenHalfDepth+.5)}
                << "\n    radii = 100 100 0.5\n}\n";
        }
    }

    void figure(const StageSeat &seat, const StageSeat *speaker, const StageSeat *other) {
        const auto first = count;
        const bool talking = &seat == speaker || &seat == other;
        const std::string id = seat.name + "_";
        const Vec p{seat.x,0,seat.z};
        const Vec front = (speaker && !talking ? head(*speaker) - head(seat) : p * -1).unit({0,0,1});
        const Vec right = front.cross(up);
        const Vec tint = pigment(seat.color);
        drum(id+"foot", p, .07, .245, .025, midnight, "stone");
        drum(id+"stem", p+up*.07, .58, .133, .011, midnight);
        drum(id+"seat", p+up*.58, .66, .219, .031, midnight, "stone");
        drum(id+"body", p+up*.66, 1.195, .19, .141, tint);
        drum(id+"collar", p+up*1.163, 1.265, .102, .022, midnight);
        if (talking) drum(id+"speaker", p+up*1.17, 1.229, .153, .017, gold, "metal");
        ball(id+"head", head(seat), stageHeadRadius, tint);
        for (int sign : {-1,1}) {
            const std::string side = sign == 1 ? "right" : "left";
            ball(id+side+"_eye", head(seat)+front*.145+right*(sign*.054), .022, {3,5,8});
            const Vec hand = p + front*.151 + right*(sign*.147);
            ball(id+side+"_hand", hand+up*(talking && sign == 1 ? 1.11 : .93), .068, porcelain);
        }
        const Vec token = p.unit({0,0,1})*.65;
        drum(id+"medal", token+up*stageScreenBottom, talking ? .847 : .809, .105, .007,
             talking ? gold : midnight, talking ? "metal" : "glaze");
        drum(id+"token", token+up*(talking ? .847 : .809), talking ? .867 : .824, .081, .006, tint);
        group(seat.name, first);
    }
};

} // namespace

std::string interactionScene(const InteractionStage &stage) {
    auto find = [&](int index) -> const StageSeat * {
        return index < 0 ? nullptr : &stage.seats.at(static_cast<std::size_t>(index));
    };
    const auto observer = find(stage.observer), speaker = find(stage.speaker);
    for (const auto &seat : stage.seats) {
        if (!std::isfinite(seat.x) || !std::isfinite(seat.z) || seat.name.empty() ||
            seat.name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != std::string::npos)
            throw std::invalid_argument("Invalid meeting seat.");
    }
    StageWriter set;
    set.out.imbue(std::locale::classic());
    set.out << std::setprecision(17) << "#vxR scene\n#format ascii 1.0\n";
    set.node("time", "vxClock") << "    start = 0\n    end = 1\n    step = 1\n    stableSamples = 1\n}\n";
    set.node("renderSettings", "vxRenderSettings")
        << "    resolution = 640 360\n    pixelSamples = 16\n    numThreads = 2\n"
           "    rayDepth = 3\n    giMultiplier = 1\n}\n";
    set.camera(observer, speaker);
    set.room();
    set.table();
    if (stage.dividerCm) {
        if (stage.dividerTop()<=stageScreenBottom || stage.dividerTop()>stageScreenTop)
            throw std::invalid_argument("Divider must finish above the table and at most 178 cm from the floor.");
        set.divider(stage.dividerTop());
    }
    const auto other=find(stage.concurrent);
    for (const auto &seat : stage.seats)
        if (&seat != observer) set.figure(seat, stage.silent?other:speaker, other);

    auto doc = Document::parse(set.out.str());
    for (const auto &group : set.groups) doc.createGroup(group.first, group.second);
    return doc.serialize();
}

} // namespace studio
