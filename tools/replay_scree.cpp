// Trace sparse Sun Court pixels through renderSpan with original film
// coordinates. The only full-size allocation is the renderer's frame storage.
#include "RenderProcess.h"
#include "Replay.h"
#include "Sampler.h"
#include "PerfStats.h"
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <charconv>

namespace vxCompute
{
struct PixelReplay
{
    static void run(RenderProcess &rp, std::istream &coordinates, std::ostream &out)
    {
        const auto camera = rp.scene()->camera();
        if (!camera || !rp.scene()->dome()) throw std::runtime_error("Expected camera and dome");
        rp.scene()->dome()->prepareSky();
        PathRng::setEnabled(true);
        Sampler sampler(rp.samples());
        const auto w = rp.properties()->rx(), h = rp.properties()->ry();
        rp.m_contactBuffer.reserve(w*h);
        out << std::setprecision(17) << "x y sample bounce event R G B a b object\n";
        unsigned count = 0;
        while (coordinates >> std::ws && !coordinates.eof())
        {
            unsigned x,y;
            if (!(coordinates >> x >> y) || x >= w || y >= h)
                throw std::runtime_error("Expected an in-frame x y pixel pair");
            const auto id = y*w+x;
            Replay::x = x;
            Replay::y = y;
            rp.renderSpan(id,1,*camera,sampler,1);
            const auto c = rp.m_contactBuffer.pixel(id);
            out << x << ' ' << y << " -1 0 mean " << c.r() << ' ' << c.g() << ' ' << c.b()
                << " 0 0 -\n";
            ++count;
        }
        if (!count || !out.flush()) throw std::runtime_error("Missing coordinates or failed log");
    }
};
}

int main(int argc, char **argv)
{
    using namespace vxCore;
    using namespace vxCompute;
    try
    {
        if (argc < 7 || argc > 10)
            throw std::runtime_error("Usage: vxr_replay scene.vx pixels.xy samples seed output.txt workers [--means] [--reference|--narrow-reference] [--exclude-pore-sun]");
        bool means = false;
        for (int i=7; i<argc; ++i)
        {
            const std::string option(argv[i]);
            if (option == "--means" && !means) means = true;
            else if (option == "--reference" && !Replay::reference()) Replay::control = Replay::Control::Isotropic;
            else if (option == "--narrow-reference" && !Replay::reference()) Replay::control = Replay::Control::Narrow;
            else if (option == "--exclude-pore-sun" && !Replay::separatePoreSun) Replay::separatePoreSun = true;
            else throw std::invalid_argument("Invalid or repeated option: " + option);
        }
        auto number = [](const std::string &s) {
            unsigned n;
            const auto r = std::from_chars(s.data(), s.data()+s.size(), n);
            if (r.ec != std::errc{} || r.ptr != s.data()+s.size())
                throw std::invalid_argument("Expected unsigned number");
            return n;
        };
        const auto samples = number(argv[3]), seed = number(argv[4]), workers = number(argv[6]);
        if (!samples || !workers)
            throw std::invalid_argument("Invalid sample or worker count");
        std::string path(argv[1]);
        std::ifstream pixels(argv[2]);
        if (!pixels || std::ifstream(argv[5])) throw std::runtime_error("Check input or choose a fresh output");
        FileUtils::path = FileUtils::removeLastFileOnRoute(path);
        auto db = std::make_shared<SceneParser>(path);
        if (db->procesScene() != VS::kSuccess) throw std::runtime_error("Scene parse failed");
        PerfStats::enable(false);
        GeoGrid::setBackend(MeshBackend::kBvh);
        auto props = std::make_shared<ImageProperties>(3840,2160);
        Scene scene(props,"bvh");
        scene.build(db,workers);
        for (const char *kind : {"vxGeometry","vxInstance","vxHeightField","vxShader"})
            for (const auto &node : db->getNodesByType(kind))
                if (node->node()) Replay::names[node->node().get()] = node->name();
        RenderProcess rp(props,samples);
        rp.setScene(&scene);
        rp.setSeed(seed);
        rp.setRayDepth(10);
        rp.setPathRng(true);
        rp.setStableSamples(true);
        rp.setDenoise(false);
        rp.setMis(true);
        std::ofstream out(argv[5]);
        if (!out) throw std::runtime_error("Cannot open replay output");
        if (!means) Replay::output = &out;
        PixelReplay::run(rp,pixels,out);
    }
    catch (const std::exception &e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
