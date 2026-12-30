#include <algorithm>
#include <cerrno>
#include <climits>
#include <cctype>
#include <cstdio>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <vector>
#include <sstream>
#include <stdexcept>
#include <sys/wait.h>
#include <thread>

#ifdef __APPLE__
#include <mach-o/dyld.h>
#include <strings.h>
#endif

#include "AccelStructure.h"
#include "AccelUnitTest.h"
#include "ShaderUnitTest.h"
#include "Clock.h"
#include "FileUtils.h"
#include "GeoGrid.h"
#include "Grid.h"
#include "GridUnitTest.h"
#include "ImageProperties.h"
#include "LightPaths.h"
#include "MathUtils.h"
#include "MathUtilsUnitTest.h"
#include "PathRng.h"
#include "PathTrace.h"
#include "MisUnitTest.h"
#include "TransformUnitTest.h"
#include "NonSequentalPool.h"
#include "PerfStats.h"
#include "RenderProcess.h"
#include "RenderWrangler.h"
#include "SceneParser.h"
#include "TimeUtils.h"
#include "Temporal.h"
#include "Vector.h"
#include "renderPresset.h"
#include "stb_image_write.h"

using namespace std::string_literals;
using timePoint = std::chrono::time_point<std::chrono::system_clock>;
using render = vxCompute::RenderProcess;
using namespace vxCore;

namespace
{
namespace fs = std::filesystem;

std::string shellSingleQuote(const std::string &text)
{
	std::string quoted = "'";
	for (char c : text)
	{
		if (c == '\'')
		{
			quoted += "'\\''";
		}
		else
		{
			quoted += c;
		}
	}
	quoted += "'";
	return quoted;
}

// Returns the command's stdout with the trailing newline removed.
// status is the exit code, or -1 when the process could not be started.
int runCommand(const std::string &command, std::string &output)
{
	output.clear();
	FILE *pipe = popen(command.c_str(), "r");
	if (pipe == nullptr)
	{
		return -1;
	}
	char buffer[512];
	while (std::fgets(buffer, sizeof(buffer), pipe) != nullptr)
	{
		output += buffer;
	}
	while (!output.empty() && (output.back() == '\n' || output.back() == '\r'))
	{
		output.pop_back();
	}
	const int status = pclose(pipe);
	if (status == -1)
	{
		return -1;
	}
	if (WIFEXITED(status))
	{
		return WEXITSTATUS(status);
	}
	return -1;
}

std::string lastLine(std::string text)
{
	const auto nl = text.find_last_of('\n');
	if (nl != std::string::npos)
	{
		text = text.substr(nl + 1);
	}
	while (!text.empty() &&
		   (text.back() == '\r' || text.back() == ' ' || text.back() == '\t'))
	{
		text.pop_back();
	}
	return text;
}

// Absolute path of the shared git directory, from `startDir` or from the
// process cwd when startDir is empty. Linked worktrees report the main
// checkout's .git, not their own gitdir.
std::string gitCommonDir(const std::string &startDir)
{
	const std::string prefix = startDir.empty()
								   ? std::string("git ")
								   : "git -C " + shellSingleQuote(startDir) + " ";
	std::string output;
	if (runCommand(prefix + "rev-parse --path-format=absolute --git-common-dir",
				   output) != 0 ||
		output.empty())
	{
		if (runCommand(prefix + "rev-parse --git-common-dir", output) != 0 ||
			output.empty())
		{
			return {};
		}
		output = lastLine(output);
		fs::path common(output);
		if (common.is_relative())
		{
			std::string top;
			if (runCommand(prefix + "rev-parse --show-toplevel", top) != 0 ||
				top.empty())
			{
				return {};
			}
			common = fs::path(lastLine(top)) / common;
		}
		return common.lexically_normal().string();
	}
	return fs::path(lastLine(output)).lexically_normal().string();
}

std::string parentDirectory(const std::string &path)
{
	const auto slash = path.find_last_of('/');
	if (slash == std::string::npos)
	{
		return {};
	}
	if (slash == 0)
	{
		return "/";
	}
	return path.substr(0, slash);
}

// Main worktree root: parent of `git rev-parse --git-common-dir`.
// The cwd is tried first, then the scene file's directory, so a render
// started in a linked worktree still lands in the shared checkout.
fs::path mainWorktreeRoot(const std::string &scenePath)
{
	std::string common = gitCommonDir({});
	if (common.empty())
	{
		const auto dir = parentDirectory(scenePath);
		if (!dir.empty())
		{
			common = gitCommonDir(dir);
		}
	}
	if (common.empty())
	{
		return {};
	}
	return fs::path(common).parent_path();
}

std::string sceneGroup(const std::string &scenePath)
{
	std::string stem = fs::path(scenePath).stem().string();
	if (stem.empty() || stem == "." || stem == "..")
	{
		stem = "render";
	}
	return stem;
}

bool pathStaysUnder(const fs::path &path, const fs::path &root)
{
	const fs::path normalPath = path.lexically_normal();
	const fs::path normalRoot = root.lexically_normal();
	auto match = std::mismatch(normalRoot.begin(), normalRoot.end(),
							   normalPath.begin(), normalPath.end());
	return match.first == normalRoot.end();
}

bool outputTaken(const fs::path &display)
{
	return fs::exists(display) || fs::exists(fs::path(display).replace_extension(".exr")) ||
		   fs::exists(fs::path(display).replace_extension(".npy"));
}

// images/<scene>/<scene>.jpg, then <scene>.0002.jpg, so a previous test stays.
fs::path uniquifyOutput(const fs::path &desired)
{
	if (!outputTaken(desired))
	{
		return desired;
	}
	const auto parent = desired.parent_path();
	const auto stem = desired.stem().string();
	const auto ext = desired.extension().string();
	for (int n = 2; n < 10000; ++n)
	{
		char suffix[16];
		std::snprintf(suffix, sizeof(suffix), ".%04d", n);
		const fs::path candidate = parent / (stem + suffix + ext);
		if (!outputTaken(candidate))
		{
			return candidate;
		}
	}
	const auto ticks =
		std::chrono::system_clock::now().time_since_epoch().count();
	return parent / (stem + "." + std::to_string(ticks) + ext);
}

bool ensureParentDir(const fs::path &file, std::string &error)
{
	std::error_code ec;
	fs::create_directories(file.parent_path(), ec);
	if (ec)
	{
		error = "Could not create " + file.parent_path().string() + ": " +
				ec.message();
		return false;
	}
	return true;
}

// Absolute --out is kept. A relative --out is placed under <main>/images/.
// No --out writes images/<scene>/<scene>.jpg in the main checkout.
std::string resolveRenderOutput(const std::string &requested,
								const std::string &scenePath, std::string &error)
{
	if (!requested.empty() && requested.front() == '/')
	{
		const fs::path dest(requested);
		if (!ensureParentDir(dest, error))
		{
			return {};
		}
		return dest.string();
	}

	const fs::path root = mainWorktreeRoot(scenePath);
	if (root.empty())
	{
		error = "Could not resolve the main checkout "
				"(git rev-parse --git-common-dir).";
		return {};
	}

	const fs::path images = root / "images";
	fs::path dest;
	if (requested.empty())
	{
		const auto group = sceneGroup(scenePath);
		dest = images / group / (group + ".jpg");
	}
	else
	{
		dest = images / requested;
	}
	dest = dest.lexically_normal();
	if (!pathStaysUnder(dest, images))
	{
		error = "Relative output must stay under " + images.string();
		return {};
	}
	if (!ensureParentDir(dest, error))
	{
		return {};
	}
	if (requested.empty())
	{
		dest = uniquifyOutput(dest);
	}
	return dest.string();
}
} // namespace

// Options of the render mode (-r). They can go anywhere on the command line.
struct RunOptions
{
	std::string accel{AccelStructure::defaultName()};
	bool seeded{false};
	std::uint64_t seed{0};
	unsigned threads{0}; // 0 keeps the renderer default.
	bool stats{false};
	std::string statsOut;
	bool quiet{false};
	bool resume{false};
	std::string stillCheckpoint;
	std::string liveView;
	bool denoise{true};
	bool mis{true};
	bool splitGlass{false};
	bool lightPaths{false};
	DetailSamples detail;
	bool caustics{false};
	bool manifold{false};
	std::string out;
	unsigned resX{0}; // 0 keeps the scene value.
	unsigned resY{0};
	unsigned samples{0};
	scalar adaptive = 0;
	int startFrame = -1;
	int frameCount = 0;
	std::string temporalInput;
	std::string pathTrace;
	std::string rng{"stream"};
	bool rngSet{false};
	bool pathTraceFull{false};
	unsigned traceX{0}, traceY{0}, traceW{0}, traceH{0};
	bool traceRect{false};
};

// Number of arguments taken by a render option (itself included) or 0 when
// arg is not one. It does not check that the value exists.
static int renderOptionArgs(const char *arg)
{
	for (const auto *name : {"--accel", "--seed", "--threads", "--stats-out",
							 "--out", "--res", "--samples", "--adaptive", "--detail", "--start-frame", "--frame-count",
							 "--path-trace", "--path-trace-rect", "--rng", "--checkpoint", "--live-view"})
	{
		if (name == std::string(arg))
		{
			return 2;
		}
	}
	for (const auto *name : {"--stats", "--resume", "--quiet", "--no-denoise", "--no-mis", "--split-glass", "--light-paths", "--caustics", "--manifold"})
	{
		if (name == std::string(arg))
		{
			return 1;
		}
	}
	return 0;
}

static bool parseUnsigned(const std::string &text, std::uint64_t &value)
{
	if (text.empty() || text.find_first_not_of("0123456789") != std::string::npos)
	{
		return false;
	}
	errno = 0;
	value = std::strtoull(text.c_str(), nullptr, 10);
	return errno == 0;
}

static bool parseRunOptions(const std::vector<std::string> &args, RunOptions &opt, bool strict = false)
{
	for (size_t i = 0; i < args.size(); ++i)
	{
		const auto &arg = args[i];
		const auto taken = renderOptionArgs(arg.c_str());

		if (taken == 0)
		{
			if (strict || (arg.rfind("--", 0) == 0 && arg != "--help"))
			{
				std::cerr << "Unknown option " << arg << ", see --help" << std::endl;
				return false;
			}
			continue;
		}

		if (taken == 1)
		{
			if (arg == "--resume")
			{
				opt.resume = true;
			}
			else if (arg == "--stats")
			{
				opt.stats = true;
			}
			else if (arg == "--quiet")
			{
				opt.quiet = true;
			}
			else if (arg == "--manifold")
				opt.manifold = opt.caustics = true;
			else if (arg == "--caustics")
				opt.caustics = true;
			else if (arg == "--split-glass")
				opt.splitGlass = true;
			else if (arg == "--light-paths")
				opt.lightPaths = true;
			else if (arg == "--no-mis")
			{
				opt.mis = false;
			}
			else
			{
				opt.denoise = false;
			}
			continue;
		}

		if (i + 1 >= args.size() || (strict && args[i + 1].rfind("--", 0) == 0))
		{
			std::cerr << "Option " << arg << " needs a value" << std::endl;
			return false;
		}

		const auto &value = args[++i];
		std::uint64_t number = 0;
		bool ok = true;

		if (arg == "--accel")
		{
			opt.accel = value;
		}
		else if (arg == "--stats-out")
		{
			opt.statsOut = value;
		}
		else if (arg == "--checkpoint")
		{
			ok = !value.empty() && value.rfind("--", 0) != 0 && opt.stillCheckpoint.empty();
			opt.stillCheckpoint = value;
		}
		else if (arg == "--live-view")
		{
			// A sidecar belongs to one standalone process, never a queue or a sequence.
			ok = !strict && opt.liveView.empty() && value.rfind("--", 0) != 0 &&
				 fs::path(value).extension() == ".vxlive";
			opt.liveView = value;
		}
		else if (arg == "--out")
		{
			opt.out = value;
		}
		else if (arg == "--seed")
		{
			ok = parseUnsigned(value, number);
			opt.seeded = true;
			opt.seed = number;
		}
		else if (arg == "--start-frame" || arg == "--frame-count")
		{
			ok = parseUnsigned(value, number) && number <= INT_MAX &&
				 (arg == "--start-frame" || number != 0);
			if (ok)
				(arg == "--start-frame" ? opt.startFrame : opt.frameCount) = static_cast<int>(number);
		}
		else if (arg == "--threads")
		{
			ok = parseUnsigned(value, number) && number > 0 && number <= 1024;
			opt.threads = static_cast<unsigned>(number);
		}
		else if (arg == "--detail")
		{
			auto &d = opt.detail;
			std::istringstream fields(value);
			std::string part;
			for (auto *field : {&d.x, &d.y, &d.width, &d.height, &d.samples})
			{
				if (!std::getline(fields, part, ',') || !parseUnsigned(part, number) || number > 1000000)
				{
					ok = false;
					break;
				}
				*field = static_cast<unsigned>(number);
			}
			ok = ok && fields.eof() && d.width && d.height && d.samples;
		}
		else if (arg == "--adaptive")
		{
			char *end = nullptr;
			opt.adaptive = std::strtod(value.c_str(), &end);
			ok = end != value.c_str() && *end == 0 && opt.adaptive > 0 && opt.adaptive <= 1;
		}
		else if (arg == "--samples")
		{
			ok = parseUnsigned(value, number) && number > 0 && number <= 1000000;
			opt.samples = static_cast<unsigned>(number);
		}
		else if (arg == "--rng")
		{
			ok = value == "stream" || value == "path";
			opt.rng = value;
			opt.rngSet = true;
		}
		else if (arg == "--path-trace")
		{
			opt.pathTrace = value;
			ok = !value.empty();
		}
		else if (arg == "--path-trace-rect")
		{
			if (value == "full")
			{
				opt.pathTraceFull = true;
				opt.traceRect = true;
			}
			else
			{
				unsigned x = 0, y = 0, w = 0, h = 0;
				ok = std::sscanf(value.c_str(), "%u,%u,%u,%u", &x, &y, &w, &h) == 4 && w > 0 && h > 0;
				opt.traceX = x;
				opt.traceY = y;
				opt.traceW = w;
				opt.traceH = h;
				opt.traceRect = ok;
				opt.pathTraceFull = false;
			}
		}
		else if (arg == "--res")
		{
			const auto x = value.find('x');
			std::uint64_t w = 0;
			std::uint64_t h = 0;
			ok = x != std::string::npos && parseUnsigned(value.substr(0, x), w) &&
				 parseUnsigned(value.substr(x + 1), h) && w > 0 && h > 0 &&
				 w <= 65536 && h <= 65536;
			opt.resX = static_cast<unsigned>(w);
			opt.resY = static_cast<unsigned>(h);
		}

		if (!ok)
		{
			std::cerr << "Bad value '" << value << "' for " << arg << std::endl;
			return false;
		}
	}

	if (!AccelStructure::create(opt.accel))
	{
		std::cerr << "Unknown acceleration structure '" << opt.accel
				  << "'. Available:";
		for (const auto &name : AccelStructure::names())
		{
			std::cerr << " " << name;
		}
		std::cerr << std::endl;
		return false;
	}

	return true;
}

// Hash the renderer itself. Git metadata can change during a render or describe
// sources that were never built into this executable.
static fs::path rendererBinary()
{
#if defined(__APPLE__)
	std::uint32_t size = 0;
	_NSGetExecutablePath(nullptr, &size);
	std::vector<char> path(size);
	if (size && _NSGetExecutablePath(path.data(), &size) == 0)
		return path.data();
#elif defined(__linux__)
	return "/proc/self/exe";
#endif
	throw std::runtime_error("Cannot locate renderer binary for --checkpoint");
}

static std::uint64_t fileFingerprint(const fs::path &path)
{
	if (!fs::is_regular_file(path))
		throw std::runtime_error("Invalid checkpoint input " + path.string());
	const auto size = fs::file_size(path);
	std::uint64_t bytes = 0;
	const auto hash = PerfStats::fnv1aFile(path.string(), &bytes);
	if (!bytes || bytes != size)
		throw std::runtime_error("Could not read checkpoint input " + path.string());
	return hash;
}

static std::uint64_t stillFingerprint(const RunOptions &o, const std::string &scene,
									  const SceneParser &parser, unsigned width, unsigned height,
									  unsigned samples, int frame, bool stable, bool pathRng, bool statsOn)
{
	// Include scene-only controls (depth, GI, mesh lighting, etc.) in the scene
	// hash. Output names, thread count and logging can change between runs.
	static const auto binary = fileFingerprint(rendererBinary());
	std::ostringstream key;
	key << "vxR-still-v1 " << binary << ' ' << fileFingerprint(scene) << ' '
		<< width << ' ' << height << ' ' << samples << ' ' << frame << ' '
		<< o.seed << ' ' << stable << ' ' << pathRng << ' ' << statsOn << ' '
		<< o.accel << ' ' << GeoGrid::backendName() << ' ' << static_cast<int>(Grid::traversal()) << ' '
		<< o.denoise << ' ' << o.mis << ' ' << o.caustics << ' ' << o.manifold << ' '
		<< o.splitGlass << ' ' << o.lightPaths << ' ' << std::hexfloat << o.adaptive << ' '
		<< o.detail.x << ' ' << o.detail.y << ' ' << o.detail.width << ' '
		<< o.detail.height << ' ' << o.detail.samples;
	// The live path itself changes on every resume. Only its span layout
	// belongs to the checkpoint identity.
	if (!o.liveView.empty()) key << " interleaved-v1";

	// Preserve the association between each asset name and its contents, even
	// if two distinct names used to point to the same file.
	std::map<fs::path, std::uint64_t> contents;
	for (const auto &asset : parser.assetPaths())
	{
		const auto path = fs::canonical(FileUtils::resolve(asset));
		auto [entry, fresh] = contents.try_emplace(path);
		if (fresh) entry->second = fileFingerprint(path);
		key << ' ' << std::quoted(asset) << ' ' << entry->second;
	}
	const auto text = key.str();
	return PerfStats::fnv1a64(text.data(), text.size());
}

static bool sameDestination(const fs::path &a, const fs::path &b)
{
	std::error_code ec;
	if (fs::equivalent(a, b, ec)) return true; // existing hard links
	const auto left = fs::weakly_canonical(fs::absolute(a));
	const auto right = fs::weakly_canonical(fs::absolute(b));
#ifdef __APPLE__
	// New files on a case-insensitive volume may have different spellings.
	return strcasecmp(left.c_str(), right.c_str()) == 0;
#else
	return left == right;
#endif
}

static void checkStillDestinations(const RunOptions &o, const fs::path &display)
{
	std::vector<fs::path> files{display, fs::path(display).replace_extension(".npy"),
								fs::path(display).replace_extension(".exr")};
	if (o.lightPaths)
	{
		const auto stem = fs::path(display).replace_extension("").string();
		for (const auto *name : pathNames)
			files.emplace_back(stem + "." + name + ".npy");
		files.emplace_back(stem + ".reconstructed.npy");
	}
	for (const auto &extra : {o.statsOut, o.stillCheckpoint, o.liveView})
	{
		if (extra.empty()) continue;
		for (const auto &file : files)
			if (sameDestination(extra, file))
				throw std::runtime_error("Checkpoint, stats, live view and image outputs must be distinct: " + extra);
		files.emplace_back(extra);
	}
}

// Record the actual published paths, including automatically numbered stills.
// A metadata check avoids rereading hundreds of MB for each 4K master.
class QueueCheckpoint
{
	fs::path prefix, record;
	std::string signature;
	bool resume;
	std::vector<std::string> outputs;

	static std::string stamp(const std::string &path)
	{
		std::error_code ec;
		if (!fs::is_regular_file(path, ec))
			return {};
		const auto size = fs::file_size(path, ec);
		if (ec || !size)
			return {};
		const auto time = fs::last_write_time(path, ec);
		if (ec)
			return {};
		std::ostringstream out;
		out << std::quoted(path) << ' ' << size << ' ' << std::chrono::duration_cast<std::chrono::nanoseconds>(time.time_since_epoch()).count();
		return out.str();
	}

	bool complete() const
	{
		std::ifstream in(record);
		std::string line;
		if (!std::getline(in, line) || line != signature)
			return false;
		size_t count = 0;
		while (std::getline(in, line))
		{
			if (line == "done " + std::to_string(count))
				return count != 0 && in.peek() == EOF;
			std::istringstream row(line);
			std::string path;
			if (!(row >> std::quoted(path)) || stamp(path) != line)
				return false;
			++count;
		}
		return false;
	}

	void publish() const
	{
		const auto temp = record.string() + ".tmp";
		std::ofstream out(temp);
		out << signature << '\n';
		for (const auto &path : outputs)
		{
			const auto entry = stamp(path);
			if (entry.empty())
				throw std::runtime_error("Missing or empty render output: " + path);
			out << entry << '\n';
		}
		out << "done " << outputs.size() << '\n';
		out.close();
		if (!out)
			throw std::runtime_error("Cannot write queue state: " + temp);
		fs::rename(temp, record);
	}

public:
	QueueCheckpoint(fs::path base, const std::string &scene, const RunOptions &o, bool restart)
		: prefix(std::move(base)), resume(restart)
	{
		std::ostringstream key;
		key << "vxR-queue-v1 " << std::quoted(fs::absolute(scene).string()) << ' '
			<< PerfStats::fnv1aFile(scene) << ' ' << o.accel << ' ' << o.seeded << ' '
			<< o.seed << ' ' << o.resX << ' ' << o.resY << ' ' << o.samples << ' '
			<< o.denoise << ' ' << o.mis << ' ' << std::quoted(o.out) << ' '
			<< std::quoted(o.statsOut);
		if (o.adaptive > 0)
			key << " adaptive-v2 " << std::hexfloat << o.adaptive;
		if (o.manifold)
			key << " manifold-v1";
		if (o.caustics)
			key << " caustics-v1";
		if (o.splitGlass)
			key << " split-glass-v1";
		if (o.lightPaths)
			key << " light-paths-v1";
		if (o.detail.samples)
			key << " detail-v1 " << o.detail.x << ' ' << o.detail.y << ' ' << o.detail.width
				<< ' ' << o.detail.height << ' ' << o.detail.samples;
		signature = key.str();
	}

	void assetDependency(const std::string &path, const std::string &kind)
	{
		signature += " " + kind + "-v1 " + std::to_string(PerfStats::fnv1aFile(path));
	}

	void stillDependency(std::uint64_t key)
	{
		signature += " still-v1 " + std::to_string(key);
	}

	bool begin(const std::string &unit)
	{
		record = prefix.string() + "." + unit;
		outputs.clear();
		if (resume && complete())
		{
			std::cout << "[queue] Skipping completed " << unit << std::endl;
			return false;
		}
		// Preserve prior records on a failed retry. complete() verifies every
		// output stamp, so an interrupted rewrite invalidates itself.
		return true;
	}

	void add(const std::string &path) { outputs.push_back(fs::absolute(path).string()); }
	void finish() const { publish(); }
};

static int renderScene(std::string scenePath, const RunOptions &opt,
					   QueueCheckpoint *checkpoint = nullptr)
{
	timePoint start = std::chrono::system_clock::now();
	const auto totalStart = std::chrono::steady_clock::now();

	const bool statsOn = opt.stats || !opt.statsOut.empty();
	if (statsOn && !PerfStats::compiledIn())
	{
		std::cerr << "--stats needs a build without VXR_PERF_STATS=OFF" << std::endl;
		return 2;
	}
	PerfStats::reset();
	PerfStats::enable(statsOn);
	PerfStats::setQuiet(opt.quiet);

	std::cout << "Start program" << std::endl;

	FileUtils::path = FileUtils::removeLastFileOnRoute(scenePath);
	std::cout << "\t Captured scene file argument: " << scenePath << std::endl;

	// TODO:find a home for this next two lines of code.
	std::shared_ptr<SceneParser> sceneParser;
	{
		ScopedPhase parsePhase(Phase::kSceneParse);
		sceneParser = std::make_shared<SceneParser>(scenePath);
		try
		{
			if (sceneParser->procesScene() != VS::kSuccess) return 1;
		}
		catch (const std::exception &error)
		{
			std::cerr << "Invalid scene " << scenePath << ": " << error.what() << '\n';
			return 1;
		}
	}
	std::shared_ptr<Scene> m_scene;

	const auto settings = sceneParser->getNodesByType("vxRenderSettings");
	if (settings.empty())
	{
		std::cerr << "Missing render settings in " << scenePath << '\n';
		return 1;
	}
	bool dolly = false, stableSamples = false, pathRng = opt.rng == "path";
	scalar from = 0, to = 0, focus = 0;
	v3s origin, forward;
	int frameStart = 0;
	int frameEnd = 1;
	for (const auto &timeOption : sceneParser->getNodesByType("vxClock"))
	{
		const scalar first = timeOption->getScalar("start");
		const scalar end = timeOption->getScalar("end");
		if (!(first >= INT_MIN && end <= INT_MAX && first < end && end - first <= INT_MAX &&
			  std::trunc(first) == first && std::trunc(end) == end))
		{
			std::cerr << "vxClock needs an increasing range of integer frame numbers\n";
			return 1;
		}
		frameStart = static_cast<int>(first);
		frameEnd = static_cast<int>(end);
		for (const auto &[key, value] : timeOption->attributes())
		{
			if (key == "stableSamples")
			{
				if (value.valueType != ValueType::kInt || (value.asInt() != 0 && value.asInt() != 1))
				{
					std::cerr << "stableSamples must be 0 or 1\n";
					return 1;
				}
				stableSamples = value.asInt() == 1;
				continue;
			}
			if (key == "pathRng")
			{
				if (value.valueType != ValueType::kInt || (value.asInt() != 0 && value.asInt() != 1))
				{
					std::cerr << "pathRng must be 0 or 1\n";
					return 1;
				}
				if (!opt.rngSet)
					pathRng = value.asInt() == 1;
				continue;
			}
			if (key != "dollyStart" && key != "dollyEnd")
				continue;
			if (value.valueType != ValueType::kScalar && value.valueType != ValueType::kInt)
			{
				std::cerr << "Dolly offsets must be numeric\n";
				return 1;
			}
			dolly = true;
			(key == "dollyStart" ? from : to) = timeOption->getScalar(key);
		}
	}

	if (settings.size() > 1 && (!opt.out.empty() || !opt.statsOut.empty()))
	{
		std::cerr << "Explicit output names require a single active vxRenderSettings node\n";
		return 1;
	}
	// The scene build draws random numbers too (Grid::createRandom).
	const bool seeded = opt.seeded || stableSamples || pathRng;
	const bool recoverable = !opt.stillCheckpoint.empty();
	if (!opt.liveView.empty() && (!seeded || dolly || settings.size() != 1 || frameEnd - frameStart != 1 ||
				checkpoint || !opt.temporalInput.empty() || !opt.pathTrace.empty() || opt.traceRect))
	{
		std::cerr << "--live-view needs a single seeded still without queues, a dolly, temporal filtering or path diagnostics\n";
		return 1;
	}
	if (recoverable && (!seeded || dolly || settings.size() != 1 || frameEnd - frameStart != 1 ||
						!opt.temporalInput.empty() || !opt.pathTrace.empty() || opt.traceRect))
	{
		std::cerr << "--checkpoint needs a single seeded still (--seed N, --rng path or stableSamples), "
					 "without dolly, temporal filtering or path tracing\n";
		return 1;
	}
	if (seeded)
		MU::seedRand(opt.seed, ~std::uint64_t(0));

	// Select a window only after fixing the original easing interval. Frame
	// numbers, camera poses and per-frame queue records stay absolute.
	const DollyPath trajectory{frameStart, frameEnd, from, to};
	if (opt.startFrame >= 0 || opt.frameCount > 0)
	{
		const int first = opt.startFrame >= 0 ? opt.startFrame : frameStart;
		if (!dolly || frameStart < 0 || first < frameStart || first >= frameEnd ||
			opt.frameCount > frameEnd - first || !std::isfinite(from) || !std::isfinite(to))
		{
			std::cerr << "Expected a dolly and a frame range within its clock\n";
			return 1;
		}
		frameStart = first;
		if (opt.frameCount) frameEnd = first + opt.frameCount;
	}
	if (!opt.temporalInput.empty())
	{
		const auto resolution = settings.front()->getVector2d("resolution");
		auto properties = std::make_shared<ImageProperties>(opt.resX ? opt.resX : resolution.x(),
														 opt.resY ? opt.resY : resolution.y());
		auto scene = std::make_shared<Scene>(properties, opt.accel);
		scene->build(sceneParser);
		filterDolly(*scene, trajectory, frameStart, frameEnd, opt.threads, opt.temporalInput, opt.out);
		return 0;
	}

	const bool exrOnly = dolly && fs::path(opt.out).extension() == ".exr";
	if ((dolly && (opt.out.empty() || frameStart < 0 ||
				   !std::isfinite(from) || !std::isfinite(to))) ||
		(opt.resume && !exrOnly) || (exrOnly && statsOn))
	{
		std::cerr << "Dolly needs --out and a valid frame range. --resume requires a dolly EXR, which does not support display stats.\n";
		return 1;
	}

	// A per-span checkpoint provides a stronger dependency key for this job.
	if (checkpoint && !recoverable)
	{
		for (const auto &volume : sceneParser->getNodesByType("vxVolume"))
			for (const auto &[key,value] : volume->attributes())
				if (key == "densityFile" && value.valueType == ValueType::kString)
					checkpoint->assetDependency(FileUtils::resolve(value.asString()), "density");

		for (const auto &field : sceneParser->getNodesByType("vxHeightField"))
			if (const auto *file = field->attribute("filePath"); file && file->valueType == ValueType::kString)
				checkpoint->assetDependency(FileUtils::resolve(file->asString()), "height");

		for (const auto &camera : sceneParser->getNodesByType("vxCamera"))
			if (const auto *file = camera->attribute("lensFile"); file && file->valueType == ValueType::kString)
				checkpoint->assetDependency(FileUtils::resolve(file->asString()), "lens");
		bool textured = false;
		for (const auto &shader : sceneParser->getNodesByType("vxShader"))
			for (const auto &[key,value] : shader->attributes())
				if ((key == "albedoMap" || key == "roughnessMap") && value.valueType == ValueType::kString)
				{
					textured = true;
					checkpoint->assetDependency(FileUtils::resolve(value.asString()), key);
				}
		for (const auto &mesh : sceneParser->getNodesByType("vxGeometry"))
			if (textured || mesh->attribute("prototype") || mesh->attribute("emission"))
				checkpoint->assetDependency(FileUtils::resolve(mesh->getString("filePath")), "mesh");
	}

	// Stateful animations must replay earlier simulation steps. Dolly poses
	// are absolute, so each dolly frame can be checkpointed independently.
	if (checkpoint && !dolly && !recoverable && !checkpoint->begin("job"))
		return 0;
	size_t pass = 0;
	for (const auto &renderSettings : settings)
	{
		++pass;
		for (int i = frameStart; i < frameEnd; i++)
		{
			if (checkpoint && dolly && !checkpoint->begin(
					"pass" + std::to_string(pass) + ".frame" + std::to_string(i)))
				continue;
			std::string pathError;
			fs::path request(opt.out);
			if (dolly || (!opt.out.empty() && frameEnd - frameStart > 1))
			{
				if (!request.has_extension()) request.replace_extension(".jpg");
				char suffix[32];
				std::snprintf(suffix, sizeof(suffix), ".%04d", i);
				request = request.parent_path() / (request.stem().string() + suffix + request.extension().string());
			}
			const auto fileName = resolveRenderOutput(request.string(), scenePath, pathError);
			if (fileName.empty())
			{
				std::cerr << pathError << std::endl;
				return 1;
			}
			auto ext = fs::path(fileName).extension().string();
			std::transform(ext.begin(), ext.end(), ext.begin(),
						   [](unsigned char c) { return std::tolower(c); });
			if (ext == ".npy" || (ext == ".exr" && !exrOnly))
			{
				std::cerr << "Use .jpg or .png for stills or .exr for a dolly sequence.\n";
				return 1;
			}
			if (exrOnly && fs::exists(fileName))
			{
				if (opt.resume && fs::is_regular_file(fileName) && fs::file_size(fileName) > 0)
				{
					if (checkpoint)
					{
						checkpoint->add(fileName);
						checkpoint->finish();
					}
					std::cout << "Skipping " << fileName << std::endl;
					continue;
				}
				std::cerr << "Output exists: " << fileName << std::endl;
				return 1;
			}
			const auto resolution = renderSettings->getVector2d("resolution");
			const unsigned width = opt.resX ? opt.resX : resolution.x();
			const unsigned height = opt.resY ? opt.resY : resolution.y();
			const unsigned samples =
				opt.samples ? opt.samples : renderSettings->getInt("pixelSamples");
			const auto rayDepth = renderSettings->getInt("rayDepth");
			const auto giMultiplier = renderSettings->getScalar("giMultiplier");

			if (!opt.liveView.empty())
			{
				try
				{
					checkStillDestinations(opt, fileName);
					if (fs::symlink_status(opt.liveView).type() != fs::file_type::not_found)
						throw std::runtime_error("Choose a new .vxlive path: " + opt.liveView);
					if (!ensureParentDir(fs::absolute(opt.liveView), pathError))
						throw std::runtime_error(pathError);
				}
				catch (const std::exception &error)
				{
					std::cerr << "Cannot prepare --live-view: " << error.what() << '\n';
					return 1;
				}
			}
			std::uint64_t stillKey = 0;
			if (recoverable)
			{
				try
				{
					checkStillDestinations(opt, fileName);
					stillKey = stillFingerprint(opt, scenePath, *sceneParser, width, height,
												samples, i, stableSamples, pathRng, statsOn);
					if (checkpoint)
					{
						checkpoint->stillDependency(stillKey);
						if (!checkpoint->begin("job")) return 0;
					}
					if (!ensureParentDir(fs::absolute(opt.stillCheckpoint), pathError))
						throw std::runtime_error(pathError);
				}
				catch (const std::exception &error)
				{
					std::cerr << "Cannot prepare --checkpoint: " << error.what() << '\n';
					return 1;
				}
			}

			// Img properties for render.
			auto renderProperties =
				std::make_shared<ImageProperties>(width, height);
			render rp(renderProperties, samples);
			rp.setLiveView(opt.liveView);
			if (recoverable)
				rp.setCheckpoint(opt.stillCheckpoint, stillKey);
			if (const auto *field = renderSettings->attribute("meshLightSamples"))
			{
				if (field->valueType != ValueType::kInt || field->asInt() < 1)
				{
					std::cerr << "meshLightSamples must be a positive integer\n";
					return 1;
				}
				rp.setMeshLightSamples(static_cast<unsigned>(field->asInt()));
			}
			if (opt.threads)
			{
				rp.setNMaxThreads(opt.threads);
			}
			if (seeded)
			{
				rp.setSeed(opt.seed);
			}

			if (m_scene == nullptr)
			{
				ScopedPhase buildPhase(Phase::kSceneBuild);
				m_scene = std::make_shared<Scene>(renderProperties, opt.accel);
				try
				{
					m_scene->build(sceneParser, rp.nMaxThreads());
					if (dolly)
					{
						auto camera = m_scene->camera();
						if (!camera || !(camera->focusDistance() > std::max(from, to)))
							throw std::invalid_argument("Dolly needs a camera and cannot pass its focus");
						origin = camera->transform().origin();
						forward = camera->lookRay().direction().unit();
						focus = camera->focusDistance();
					}
				}
				catch (const std::invalid_argument &error)
				{
					std::cerr << "Invalid scene parameter: " << error.what() << std::endl;
					return 1;
				}
			}
			else
			{
				m_scene->setProperties(renderProperties);
				m_scene->camera()->setProperties(renderProperties);

				std::cout << "\t\tRender process: " << TimeUtils::decorateTime(start, 2)
						  << std::endl;
			}

			if (dolly)
			{
				// Absolute poses allow any frame to restart without accumulated motion.
				const scalar offset = trajectory.offset(i);
				auto camera = m_scene->camera();
				auto transform = camera->transform();
				transform.setOrigin(origin + forward * offset);
				camera->setTransform(transform);
				try
				{
					camera->setFocusDistance(focus - offset);
				}
				catch (const std::invalid_argument &error)
				{
					std::cerr << "Invalid focus at frame " << i << " — " << error.what() << std::endl;
					return 1;
				}
				std::cout << "Frame " << i << " dolly " << offset << " focus " << focus - offset << std::endl;
			}

			rp.setStableSamples(stableSamples);
			rp.setPathRng(pathRng);
			rp.setPathTraceFrame(i);
			if (!opt.pathTrace.empty())
			{
				vxCompute::PathTrace::configure(opt.pathTrace, i, opt.traceX, opt.traceY,
												opt.traceRect && !opt.pathTraceFull ? opt.traceW : 0,
												opt.traceRect && !opt.pathTraceFull ? opt.traceH : 0,
												opt.pathTraceFull);
			}
			else
			{
				vxCompute::PathTrace::configure({}, i, 0, 0, 0, 0, false);
			}
			rp.setScene(m_scene.get());
			rp.setDatabase(sceneParser);
			rp.setGIMultiplier(giMultiplier);
			rp.setVisSamples(samples);
			rp.setRayDepth(rayDepth);
			rp.setSamples(samples);
			rp.setAdaptiveTolerance(opt.adaptive);
			rp.setDenoise(opt.denoise);
			rp.setMis(opt.mis);
			rp.setManifold(opt.manifold);
			rp.setCaustics(opt.caustics);
			rp.setSplitGlass(opt.splitGlass);
			rp.setLightPaths(opt.lightPaths);
			rp.setDetailSamples(opt.detail);

			// create the render process

			// creates the bucket list (vector) using the img
			// description.
			// rp.createBucketList(samples);

			// executes the render.
			PerfStats::resetCounters();
			if (rp.execute() == Status::code::kError)
			{
				return 1;
			}
			if (opt.adaptive > 0)
				std::cout << "Mean primary samples per pixel (including pilot): "
						  << scalar(rp.primarySamples()) / renderProperties->numPixels() << std::endl;
			PerfStats::setPhase(Phase::kRenderWall, rp.renderSeconds());
			PerfStats::setPhase(Phase::kRenderExecute,
								PerfStats::phase(Phase::kRenderExecute) + rp.restoredSeconds());
			{
				char seconds[32];
				snprintf(seconds, sizeof(seconds), "%.4f", rp.renderSeconds());
				std::cout << "\t\tRender time, threads only: " << seconds << " s"
						  << std::endl;
			}

			std::cout << "\t\tFinished render : " << TimeUtils::decorateTime(start, 2)
					  << std::endl;

			if (exrOnly)
			{
				const auto temp = fileName + ".part";
				if (!rp.writeLinearExr(temp))
					return 1;
				std::error_code ec;
				fs::rename(temp, fileName, ec);
				if (ec)
				{
					std::cerr << "Cannot publish " << fileName << ": " << ec.message() << std::endl;
					return 1;
				}
				if (checkpoint)
				{
					checkpoint->add(fileName);
					checkpoint->finish();
				}
				std::cout << "Finished " << fileName << std::endl;
				continue;
			}

			// Preserve the original radiance before invoking any float-only codec or filter.
			const auto npyName = fs::path(fileName).replace_extension(".npy").string();
			{
				ScopedPhase encodePhase(Phase::kImageEncode);
				if (!rp.writeLinearNpy(npyName))
				{
					std::cerr << "Could not write RGB64 master " << npyName << std::endl;
					return 1;
				}
				std::cout << "\t\tLinear RGB (64 bits per channel) " << npyName << std::endl;
			}
			const unsigned char *bff = nullptr;
			{
				ScopedPhase convertPhase(Phase::kImageConvert);
				bff = rp.generateImage();
			}

			std::cout << "\t\tEnded creation of the image: "
					  << TimeUtils::decorateTime(start, 2) << std::endl;

			if (!bff)
				return 1;
			{
				std::vector<std::string> planes;
				if (opt.lightPaths)
				{
					ScopedPhase encodePhase(Phase::kImageEncode);
					if (!rp.writeLightPaths(fs::path(fileName).replace_extension("").string(), planes))
						return 1;
					std::cout << "\t\tSaved " << planes.size() << " RGB64 light path files" << std::endl;
				}
				const auto exrName = fs::path(fileName).replace_extension(".exr").string();
				{
					ScopedPhase encodePhase(Phase::kImageEncode);
					if (!rp.writeLinearExr(exrName))
						return 1;
					std::cout << "\t\tLinear float32 EXR " << exrName << std::endl;
				}

				std::cout << "Opening file: "s << fileName << " to write."s
						  << std::endl;

				const bool asPng = ext == ".png";
				int written = 0;
				{
					ScopedPhase encodePhase(Phase::kImageEncode);
					if (asPng)
					{
						written = stbi_write_png(
							fileName.c_str(), renderProperties->rx(),
							renderProperties->ry(), 4, bff,
							renderProperties->rx() * 4);
					}
					else
					{
						written = stbi_write_jpg(
							fileName.c_str(), renderProperties->rx(),
							renderProperties->ry(), 4, bff, 100);
					}
				}
				if (written == 0)
				{
					std::cout << "Could not write file: "s << fileName << std::endl;
					return 1;
				}

				if (checkpoint)
				{
					checkpoint->add(npyName);
					for (const auto &plane : planes) checkpoint->add(plane);
					checkpoint->add(exrName);
					checkpoint->add(fileName);
				}
				std::cout << "\t\tFile saved :"s << fileName << std::endl;

				std::cout << "\t\tFinished image generation : "
						  << TimeUtils::decorateTime(start, 2) << std::endl;

				if (statsOn)
				{
					PerfRunInfo info;
					info.scenePath = scenePath;
					info.accel = m_scene->accelName();
					info.imagePath = fileName;
					info.width = renderProperties->rx();
					info.height = renderProperties->ry();
					info.pixelSamples = samples;
					info.detail = opt.detail;
					info.adaptiveTolerance = opt.adaptive;
					info.highlightPixels = rp.highlightPixels();
					info.primarySamples = rp.primarySamples();
					info.restoredPixels = rp.restoredPixels();
					info.restoredSeconds = rp.restoredSeconds();
					info.rayDepth = rayDepth;
					info.manifold = opt.manifold && opt.mis;
					info.caustics = opt.caustics && opt.mis;
					info.splitGlass = opt.splitGlass && opt.mis;
					info.lightPaths = opt.lightPaths;
					info.threads = rp.activeThreads();
					info.hardwareThreads = std::thread::hardware_concurrency();
					info.seeded = seeded;
					info.seed = opt.seed;
					info.imageRgbaHash = PerfStats::fnv1a64(
						bff, std::size_t(info.width) * info.height * 4);
					info.jpegHash = PerfStats::fnv1aFile(fileName, &info.jpegBytes);

					PerfStats::setPhase(
						Phase::kTotal,
						std::chrono::duration<double>(
							std::chrono::steady_clock::now() - totalStart)
							.count() + info.restoredSeconds);
					PerfStats::printSummary(std::cout, info);

					if (!opt.statsOut.empty())
					{
						auto path = opt.statsOut;
						if (trajectory.end - trajectory.start > 1)
						{
							path += "." + std::to_string(i);
						}
						if (!PerfStats::writeJson(path, info))
						{
							std::cerr << "Could not write stats file " << path
									  << std::endl;
							return 1;
						}
						if (checkpoint)
							checkpoint->add(path);
						std::cout << "Stats written to " << path << std::endl;
					}
				}
			}

			if (checkpoint && dolly)
				checkpoint->finish();
			std::cout << "\tEnded frame " << std::endl;

			if (dolly || i + 1 == frameEnd)
				continue;
			if (!m_scene->grids().empty())
			{
				m_scene->grids().front()->playGameOfLife();
				// The voxels changed, so did the occupancy used to skip space.
				m_scene->grids().front()->rebuildOccupancy();
			}
			auto tr = m_scene->camera()->transform();
			tr.setOrigin(tr.origin() - v3s(.001, -0.001, .0011));

			m_scene->camera()->setTransform(tr);
		}
	}
	if (checkpoint && !dolly)
		checkpoint->finish();
	std::cout << "done!" << std::endl;
	return 0;
}

struct RenderJob
{
	std::string scene;
	RunOptions options;
	size_t line = 0;
};

static int runQueue(int argc, char *argv[])
{
	if (argc < 3)
	{
		std::cerr << "Usage: vxR --queue <file> [render options]\n";
		return 2;
	}
	std::ifstream input(argv[2]);
	if (!input)
	{
		std::cerr << "Cannot open queue " << argv[2] << '\n';
		return 2;
	}
	RunOptions defaults;
	if (!parseRunOptions({argv + 3, argv + argc}, defaults, true))
		return 2;
	if (!defaults.out.empty() || !defaults.statsOut.empty() || !defaults.stillCheckpoint.empty())
	{
		std::cerr << "Put --out, --stats-out and --checkpoint on individual queue lines\n";
		return 2;
	}

	const bool resumeQueue = defaults.resume;
	defaults.resume = false; // Per-line --resume retains standalone EXR semantics.
	std::vector<RenderJob> jobs;
	std::string line;
	size_t number = 0;
	while (std::getline(input, line))
	{
		++number;
		std::istringstream row(line);
		row >> std::ws;
		if (row.eof() || row.peek() == '#')
			continue;
		auto error = [&](const std::string &message) {
			std::cerr << argv[2] << ':' << number << ": " << message << '\n';
			return 2;
		};
		RenderJob job{"", defaults, number};
		std::vector<std::string> options;
		if (!(row >> std::quoted(job.scene)) || job.scene.empty())
			return error("expected scene path");
		while (row >> std::ws && !row.eof())
		{
			std::string token;
			if (!(row >> std::quoted(token)) || token.empty())
				return error("invalid or empty argument");
			options.push_back(token);
		}
		if (!parseRunOptions(options, job.options, true))
			return error("invalid render options");
		if (!job.options.stillCheckpoint.empty())
		{
			try
			{
				for (const auto &previous : jobs)
					if (!previous.options.stillCheckpoint.empty() &&
						sameDestination(previous.options.stillCheckpoint, job.options.stillCheckpoint))
						return error("Each queue job needs a distinct --checkpoint path");
			}
			catch (const fs::filesystem_error &failure)
			{
				return error(failure.what());
			}
		}
		if (!fs::is_regular_file(job.scene) || !std::ifstream(job.scene))
			return error("cannot read scene " + job.scene);
		jobs.push_back(std::move(job));
	}
	if (input.bad() || jobs.empty())
	{
		std::cerr << "Unreadable or empty queue: " << argv[2] << '\n';
		return 2;
	}

	const fs::path state = std::string(argv[2]) + ".state";
	std::error_code ec;
	fs::create_directories(state, ec);
	if (ec)
	{
		std::cerr << "Cannot create " << state << ": " << ec.message() << '\n';
		return 1;
	}
	vxr::RenderWrangler queue(jobs.size());
	const bool success = queue.run([&](size_t i) {
		const auto &job = jobs[i];
		std::cout << "[queue " << i + 1 << "/" << queue.count() << "] " << job.scene << std::endl;
		try
		{
			QueueCheckpoint checkpoint(state / std::to_string(i + 1), job.scene,
									   job.options, resumeQueue);
			return renderScene(job.scene, job.options, &checkpoint) == 0;
		}
		catch (const std::exception &e)
		{
			std::cerr << e.what() << '\n';
			return false;
		}
	});
	if (!success)
	{
		const auto &job = jobs[queue.completed()];
		std::cerr << argv[2] << ':' << job.line << ": failed " << job.scene
				  << " after " << queue.completed() << " completed jobs\n";
		return 1;
	}
	std::cout << "[queue] Completed " << queue.completed() << " jobs\n";
	return 0;
}

static int executeRenderProcess(int argc, char *argv[])
{
	RunOptions options;
	if (!parseRunOptions({argv + 1, argv + argc}, options))
		return 2;
	for (int i = 1; i + 1 < argc; ++i)
		if (argv[i] == "-scene"s)
			return renderScene(argv[i + 1], options);
	std::cerr << "Expected -scene <file.vx>\n";
	return 2;
}

static int runTemporal(int argc, char *argv[])
{
	std::uint64_t count = 0;
	if (argc < 6 || !*argv[3] || !parseUnsigned(argv[5], count) || count == 0 || count > INT_MAX)
	{
		std::cerr << "Usage: vxR --temporal scene.vx input.exr output.exr count [--start-frame N --threads N --seed N --res WxH --accel name]\n";
		return 2;
	}
	for (int i=6; i<argc; i+=2)
	{
		const std::string arg = argv[i];
		if (arg != "--threads" && arg != "--seed" && arg != "--res" && arg != "--accel" && arg != "--start-frame")
		{
			std::cerr << "Unsupported temporal option " << arg << '\n';
			return 2;
		}
	}
	RunOptions opt;
	if (!parseRunOptions({argv + 6, argv + argc}, opt, true)) return 2;
	opt.temporalInput = argv[3];
	opt.out = argv[4];
	opt.frameCount = static_cast<int>(count);
	opt.quiet = true;
	try { return renderScene(argv[2], opt); }
	catch (const std::exception &e)
	{
		std::cerr << "Temporal filtering failed: " << e.what() << '\n';
		return 1;
	}
}

int printHelp()
{
	//! TODO: this help could be written in external file
	//! and be read in compilation time.
	std::cout << "vxR 0.2.0" << std::endl
			  << std::endl
			  << "\t Non realtime render for solid voxels" << std::endl
			  << "\t vxR [-at] | [-allTests] to perform unit tests." << std::endl
			  << "\t vxR [-help] | [--help] for this help" << std::endl
			  << "\t vxR --temporal scene.vx input.exr output.exr count [--start-frame N --threads N --seed N --res WxH --accel name]" << std::endl
			  << "\t vxR --queue <file> [options] render one scene per line" << std::endl
			  << "\t vxR -r -scene <file.vx> [options] to render" << std::endl
			  << std::endl
			  << "\t render options:" << std::endl
			  << "\t   --accel <name>      acceleration structure (default: "
			  << AccelStructure::defaultName() << "; available:";
	for (const auto &name : AccelStructure::names())
	{
		std::cout << " " << name;
	}
	std::cout << ")" << std::endl
			  << "\t   --seed <n>          reproducible render, same image for any thread count" << std::endl
			  << "\t   --threads <n>       render threads (default: min(cores, 6))" << std::endl
			  << "\t   --res <W>x<H>       override scene resolution" << std::endl
			  << "\t   --adaptive <0..1>   positive RGB error target, --samples caps total work" << std::endl
			  << "\t   --samples <n>       override scene pixelSamples" << std::endl
			  << "\t   --out <file>       display .jpg/.png or dolly sequence .exr." << std::endl
			  << "\t                     An absolute path is used as given. A relative" << std::endl
			  << "\t                     path is written under the main checkout's images/." << std::endl
			  << "\t                     Default: images/<scene>/<scene>.jpg" << std::endl
			  << "\t                     (.0002 suffix when that file already exists)." << std::endl
			  << "\t                     Also writes raw float64 RGB .npy and float32 .exr." << std::endl
			  << "\t   --resume            resume a saved queue or skip completed dolly EXRs" << std::endl
			  << "\t   --checkpoint <file> save and restore a seeded still (per job in queues)" << std::endl
			  << "\t   --live-view <new.vxlive> publish completed pixels and linear Y for one seeded still" << std::endl
			  << "\t                     With --checkpoint, resume with a fresh live path each time." << std::endl
			  << "\t   --start-frame N     begin at absolute dolly frame N without retiming the shot" << std::endl
			  << "\t   --frame-count N     render N dolly frames (default: through the clock end)" << std::endl
			  << "\t   --stats             print counters, timings and sanity checks" << std::endl
			  << "\t   --stats-out <file>  write them as JSON (implies --stats)" << std::endl
			  << "\t   --quiet             skip the per ray debug print" << std::endl
			  << "\t   --no-denoise        skip filtering EXR and display (NPY is always raw)" << std::endl
			  << "\t   --manifold          solve smooth sphere paths to the HDR sun (includes --caustics)" << std::endl
			  << "\t   --caustics          sample glass spheres from GGX receivers (MIS only)" << std::endl
			  << "\t   --split-glass       trace both legacy glass lobes at the first three vertices (MIS only)" << std::endl
			  << "\t   --detail X,Y,W,H,N  use N fixed samples per pixel in a higher-quality window" << std::endl
			  << "\t   --light-paths       separate and reconstruct light paths (stills also save RGB64 layers)" << std::endl
			  << "\t   --no-mis            BRDF-only dome sampling for GGX, legacy GI and sun otherwise" << std::endl
			  << "\t   --rng stream|path   sequential sample stream (default) or path-addressed draws" << std::endl
			  << "\t   --path-trace <dir>  write per-sample path fingerprints for A/B diagnosis" << std::endl
			  << "\t   --path-trace-rect x,y,w,h|full  detail rect for --path-trace (default: full if small)" << std::endl
			  << "\t env VXR_MESH=bvh      per-mesh triangle BVH (closest-hit, default)"
			  << std::endl
			  << "\t env VXR_MESH=csr      CSR GeoGrid + DDA"
			  << std::endl
			  << "\t env VXR_MESH=ref      old GeoGrid walk"
			  << std::endl;

	return 0;
}

int main(int argc, char *argv[])
{
	if (argc > 1 && argv[1] == "--temporal"s)
		return runTemporal(argc, argv);
	if (argc > 1 && argv[1] == "--queue"s)
		return runQueue(argc, argv);

	auto program(0u);
	bool optionSeen{false};
	int exitCode{0};

	// Depending on arguments the execution will be different.
	// Here we extract the elements on the input argument array
	// and record the behaviour for the program.
	if (argc > 1)
	{
		std::cout << "Extra arguments detected " << std::endl;

		for (int i = 1; i < argc; i++)
		{
			std::cout << "\t arc   " << argv[i] << std::endl;
			if (argv[i] == "-r"s)
			{
				program = 3;
				break;
			}

			// Render options are valid anywhere, with or without a value.
			if (const auto taken = renderOptionArgs(argv[i]))
			{
				optionSeen = true;
				i += taken - 1;
				continue;
			}

			if (memcmp(argv[i], "-allTests", 9) == 0 ||
				memcmp(argv[i], "-at", 3) == 0)
			{
				program = 2;
			}

			if (memcmp(argv[i], "--help", 6) == 0 || memcmp(argv[i], "-help", 5) == 0)
			{
				program = 1;
			}

			// If there are more arguments and are not recognized
			// printing help should be executed.
			if (program == 0)
			{
				program = 1;
			}
		}
	}

	// Only render options, without -r: nothing to do but explain.
	if (program == 0 && optionSeen)
	{
		program = 1;
	}

	switch (program)
	{
	case 1:
		printHelp();
		break;
	case 2:
	{
		const int gridFails = GridUnitTest::testGrid();
		MUUnitTest::testMU();
		const int shaderFails = ShaderUnitTest::run();
		const int transformFails = TransformUnitTest::run();
		const int accelFails = AccelUnitTest::run();
		const int misFails = MisUnitTest::run();
		exitCode = (gridFails == 0 && shaderFails == 0 && accelFails == 0 &&
					transformFails == 0 && misFails == 0)
					   ? 0
					   : 1;
		break;
	}
	default:
		exitCode = executeRenderProcess(argc, argv);
		break;
	}
	return exitCode;
}
