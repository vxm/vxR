
#include <memory>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <future>
#include <limits>
#include <stdexcept>
#include <sstream>
#include <thread>
#include <unordered_map>
#include <vector>

#include "BroadPhase.h"
#include "Conductor.h"
#include "FractureCloud.h"
#include "FractureImporter.h"
#include "HeightField.h"
#include "Light.h"
#include "MathUtils.h"
#include "MeshInstance.h"
#include "QuartzPhase.h"
#include "PathRng.h"
#include "PathTrace.h"
#include "PerfStats.h"
#include "Scene.h"
#include "Subsurface.h"
#include "CompensatedSum.h"

namespace vxCore
{

class Scene;

Scene::Scene(ImagePropertiesHandle prop, const std::string &accelName)
	: m_properties(std::move(prop))
{
	m_accel = AccelStructure::create(accelName);
	if (!m_accel)
	{
		throw std::invalid_argument("unknown acceleration structure: " + accelName);
	}
}

Color Scene::transmit(Color energy, const Ray &ray, scalar limit) const
{
	for (const auto &volume : m_volumes)
		energy = volume.transmit(energy, volume.column(ray, limit));
	return energy;
}

Color Scene::propagate(const Color &energy, const Ray &ray, scalar limit, Color *scattered) const
{
	if (!hasVolumes()) return energy;
	return propagateOrders(energy, ray, limit, 0, scattered);
}

Color Scene::propagateOrders(const Color &energy, const Ray &ray, scalar limit, int remaining, Color *scattered) const
{
	Color background = energy;
	RadianceSum air;
	for (const auto &medium : m_volumes)
	{
		const scalar total = medium.column(ray, limit);
		if (!(total > 0)) continue;
		background = medium.transmit(background, total);
		if (!medium.scatters() || (m_domes.empty() && m_lights.empty())) continue;

		PERF_COUNT(kVolumeScatter);
		scalar distance;
		PathRng::Scope volumeBranch(PathRng::kVolume);
		Color weight = medium.sample(ray, limit, total, MU::getRand(), distance);
		if (vxCompute::PathTrace::enabled())
			vxCompute::PathTrace::volume(true);
		for (const auto &other : m_volumes)
			if (&other != &medium)
				weight = other.transmit(weight, other.column(ray, distance));

		const auto direction = ray.direction().unit();
		const auto point = ray.origin() + direction*distance;
		for (const auto &light : m_lights)
		{
			v3s toLight;
			Color Le;
			scalar pdf = 0;
			if (!light->sampleConnection(point, toLight, Le, pdf))
				continue;
			const Ray shadow(point, toLight, VisionType::kOpaque);
			if (light->computeShadows())
			{
				Collision blocker;
				PERF_COUNT(kRayShadow);
				if (throwRay(shadow, blocker) &&
					(light->directional() ||
					 (blocker.position() - point).dot(toLight.unit()) < toLight.length()))
					continue;
			}
			const scalar geom = light->connectionWeight(toLight, pdf);
			if (!(geom > 0))
				continue;
			const scalar phase = medium.phase(direction.dot(toLight.unit()));
			air.add(weight * attenuate(Le, shadow, light->directional()
				? std::numeric_limits<scalar>::infinity() : toLight.length()) * (phase * geom));
		}
		if (m_domes.empty()) continue;
		const auto &sky = *m_domes.front();
		// The phase proposal covers the whole sphere, even below the horizon.
		// Both proposals use the extracted sun radiance inside its disk.
		auto gather = [&](const v3s &toLight, bool phaseSample) {
			const Ray shadow(point, toLight, VisionType::kOpaque);
			Collision blocker;
			PERF_COUNT(kRayShadow);
			const bool blocked = throwRay(shadow, blocker);
			// Only the phase proposal continues. Its PDF cancels the phase
			// function. A black endpoint excludes the direct sky counted below.
			const int orders = remaining ? remaining : medium.orders();
			if (phaseSample && orders > 1)
			{
				const scalar keep = std::min(scalar(0.95), std::max(scalar(0.1),
					std::max(weight.r(), std::max(weight.g(), weight.b()))));
				if (MU::getRand() < keep)
				{
					const scalar end = blocked ? (blocker.position() - point).length()
						: std::numeric_limits<scalar>::infinity();
					const Color indirect = propagateOrders(Color::zero, shadow, end, orders - 1);
					air.add(weight * indirect / keep);
				}
			}
			if (blocked) return;
			PERF_COUNT(kDomeLookup);
			const scalar phase = medium.phase(direction.dot(toLight));
			const scalar solar = sky.hasSun() ?
				Mis::sunDiskPdf(toLight, sky.sunDirection(), sky.sunSolidAngle()) : 0;
			const auto light = solar > 0 ? sky.sunDiskRadiance() : sky.lightRadiance(toLight);
			air.add(weight * attenuate(light, shadow) * (phase / (phase + solar)));
		};
		if (sky.hasSun())
		{
			scalar pdf;
			gather(Mis::sampleSunDisk(sky.sunDirection(), sky.sunSolidAngle(), pdf), false);
		}
		gather(Subsurface::scatter(direction, medium.anisotropy()), true);
	}
	const auto source = air.value();
	if (scattered) *scattered = source;
	return background + Color(source.r(), source.g(), source.b(), 0);
}

void Scene::build(std::shared_ptr<SceneParser> nodeDB, unsigned workers)
{
	m_nodeDB = std::move(nodeDB);

	m_volumes.clear();
	for (const auto &node : m_nodeDB->getNodesByType("vxVolume"))
		m_volumes.push_back(Volume::read(*node));

	buildDefaultShader();

	buildShaders();

	buildClocks();

	buildImages();

	buildCameras();

	buildPlanes();

	buildGeometries(workers);

	buildGrids();

	buildCylinders();

	buildSpheres();

	buildFractureClouds();

	buildDomes();

	buildLights();
	buildHeatedAir();

	// Update caches
	updateCache();

	std::cout << " -- Finished building process scene -- " << std::endl;
}

std::vector<vxShaderHandle> Scene::shaders() const { return m_shaders; }

void Scene::setShaders(const std::vector<vxShaderHandle> &shaders)
{
	m_shaders = shaders;
}

std::vector<std::shared_ptr<Grid>> &Scene::grids() { return m_grids; }

void Scene::buildImages()
{
	for (const auto &node : m_nodeDB->getNodesByType("vxImage"))
	{
		auto &&gain = node->getScalar("gain");
		auto &&gamma = node->getScalar("gamma");

		auto img = createImage(FileUtils::resolve(node->getString("imagePath")), gain,
							   gamma);

		img->load();

		node->bind(img);
	}
}

static void applyTemperature(Light &light, Node &node)
{
	if (const auto *temperature = node.attribute("temperature"))
	{
		if (temperature->valueType != ValueType::kScalar &&
			temperature->valueType != ValueType::kInt)
			throw std::invalid_argument("temperature must be a kelvin number on " + node.name());
		light.setTemperature(node.getScalar("temperature"));
	}
}

static Color lightColor(Node &node)
{
	if (node.attribute("color"))
		return node.getColor("color");
	if (node.attribute("temperature"))
		return Color::white;
	return node.getColor("color");
}

void Scene::buildLights()
{
	for (const auto &node : m_nodeDB->getNodesByType("vxDirectLight"))
	{
		auto direct = createDirectLight();
		direct->setIntensity(node->getScalar("intensity"));
		// getColor() already scales 0..255 down to 0..1. lookup256()
		// would divide by 255 again and leave the sun nearly black.
		direct->setColor(lightColor(*node));
		direct->setSamples(node->getInt("samples"s));

		direct->setOrientation(node->getVector3d("orientation"s));

		std::string &&cast = node->getString("castShadows"s);
		direct->setComputeShadows(cast == "true"s);
		applyTemperature(*direct, *node);

		node->bind(direct);
	}

	for (const auto &node : m_nodeDB->getNodesByType("vxIBLight"))
	{
		auto env = createIBLight(FileUtils::resolve(node->getString("filePath")));
		env->setIntensity(node->getScalar("intensity"));
		env->setColor(lightColor(*node));
		applyTemperature(*env, *node);

		env->setSamples(node->getInt("samples"));
		env->setRadius(node->getScalar("radius"));
		env->setGain(node->getScalar("gain"));
		env->setGamma(node->getScalar("gamma"));
		env->setLowThreshold(node->getScalar("lowThreshold"));

		node->bind(env);
	}

	for (const auto &node : m_nodeDB->getNodesByType("vxAmbientLight"))
	{
		auto ambient = createAmbientLight();
		ambient->setIntensity(node->getScalar("intensity"));
		ambient->setColor(lightColor(*node));
		applyTemperature(*ambient, *node);
		ambient->setSamples(node->getInt("samples"));

		const auto transform = node->getMatrix("transform");
		ambient->setTransform(transform);

		node->bind(ambient);
	}

	for (const auto &node : m_nodeDB->getNodesByType("vxPointLight"))
	{
		auto point = createPointLight();
		point->setIntensity(node->getScalar("intensity"));
		// getColor() is already 0..1. lookup256() would divide by 255 again.
		point->setColor(lightColor(*node));
		point->setSamples(node->getInt("samples"));

		std::string &&cast = node->getString("castShadows"s);
		point->setComputeShadows(cast == "true"s);

		point->setRadius(node->getScalar("radius"));

		const auto transform = node->getMatrix("transform");
		point->setTransform(transform);
		applyTemperature(*point, *node);
		node->bind(point);
	}

	for (const auto &node : m_nodeDB->getNodesByType("vxSphereLight"))
	{
		auto point = createSphereLight();
		point->setIntensity(node->getScalar("intensity"));
		point->setColor(lightColor(*node));
		point->setSamples(node->getInt("samples"));

		std::string &&cast = node->getString("castShadows"s);
		point->setComputeShadows(cast == "true"s);

		point->setRadius(node->getScalar("radius"));

		const auto transform = node->getMatrix("transform");
		point->setTransform(transform);
		applyTemperature(*point, *node);
		node->bind(point);
	}

	for (const auto &node : m_nodeDB->getNodesByType("vxSunLight"))
	{
		auto sun = createSunLight();
		sun->setIntensity(node->getScalar("intensity"));
		sun->setOrientation(node->getVector3d("orientation"));
		// getColor() is already 0..1. lookup256() would divide by 255 again.
		sun->setColor(lightColor(*node));
		sun->setSamples(node->getInt("samples"));

		std::string &&cast = node->getString("castShadows"s);
		sun->setComputeShadows(cast == "true"s);
		sun->setRadiusMultiplier(node->getScalar("radiusMultiplier"));

		const auto transform = node->getMatrix("transform");
		sun->setTransform(transform);
		applyTemperature(*sun, *node);
		node->bind(sun);
	}

	for (const auto &node : m_nodeDB->getNodesByType("vxAreaLight"))
	{
		auto area = createAreaLight();
		area->setIntensity(node->getScalar("intensity"));
		area->setColor(lightColor(*node));
		area->setSamples(node->getInt("samples"));

		area->setMinX(node->getScalar("minX"));
		area->setMinY(node->getScalar("minY"));

		area->setMaxX(node->getScalar("maxX"));
		area->setMaxY(node->getScalar("maxY"));

		if (node->attribute("castShadows"))
		{
			std::string &&cast = node->getString("castShadows"s);
			area->setComputeShadows(cast == "true"s);
		}

		const auto transform = node->getMatrix("transform");
		area->setTransform(transform);
		applyTemperature(*area, *node);

		node->bind(area);
	}

	for (const auto &node : m_nodeDB->getNodesByType("vxSpotLight"))
	{
		auto spot = createSpotLight();
		spot->setIntensity(node->getScalar("intensity"));
		spot->setColor(lightColor(*node));
		spot->setSamples(node->attribute("samples") ? node->getInt("samples") : 1);

		if (node->attribute("castShadows"))
		{
			std::string &&cast = node->getString("castShadows"s);
			spot->setComputeShadows(cast == "true"s);
		}

		const auto transform = node->getMatrix("transform");
		spot->setTransform(transform);
		if (node->attribute("orientation"))
			spot->setOrientation(node->getVector3d("orientation"));
		else
			spot->setOrientation(transform.transformVector(v3s(0, -1, 0)));

		const scalar inner = node->attribute("minAngle") ? node->getScalar("minAngle") : 20;
		const scalar outer = node->attribute("maxAngle") ? node->getScalar("maxAngle") : 35;
		spot->setCone(inner * MU::PI / 180, outer * MU::PI / 180);
		applyTemperature(*spot, *node);
		node->bind(spot);
	}
}

void Scene::buildCameras()
{
	for (const auto &node : m_nodeDB->getNodesByType("vxCamera"))
	{
		m_camera = std::make_shared<Camera>(m_properties);

		const auto pRadius = node->getScalar("pixelRadius");
		const auto fDistance = node->getScalar("focusDistance");
		const auto focalLength = node->getScalar("focalLength");
		const auto lensSize = node->getScalar("lensSize");
		const auto hAperture = node->getScalar("horizontalAperture");
		const auto vAperture = node->getScalar("verticalAperture");
		const auto transform = node->getMatrix("transform");

		m_camera->set(v3s::zero, v3s::constZ, fDistance, hAperture, vAperture);

		m_camera->setFocalLength(focalLength);
		m_camera->setLensSize(lensSize);
		m_camera->setPixelRadius(pRadius);
		m_camera->setTransform(transform);
		for (const auto &attr : node->attributes())
		{
			if (attr.first == "thinLens")
			{
				if (!(fDistance > 0 && focalLength > 0 && lensSize >= 0))
					throw std::invalid_argument("Invalid thin lens camera dimensions");
				m_camera->setThinLens(node->getScalar("thinLens") != 0);
			}
			else if (attr.first == "glow")
			{
				m_camera->setGlow(node->getScalar("glow"));
			}
			else if (attr.first == "glowSpread")
			{
				m_camera->setGlowSpread(node->getScalar("glowSpread"));
			}
		}
		if (const auto *filter = node->attribute("pixelFilter"))
		{
			if (filter->valueType != ValueType::kString ||
				(filter->asString() != "box" && filter->asString() != "legacy"))
				throw std::invalid_argument("Expected pixelFilter \"box\" or \"legacy\"");
			m_camera->setBoxFilter(filter->asString() == "box");
		}
		auto flag = [&](const char *key, bool fallback) {
			const auto *v = node->attribute(key);
			if (!v) return fallback;
			if (v->valueType != ValueType::kInt || (v->asInt() != 0 && v->asInt() != 1))
				throw std::invalid_argument(std::string(key) + " expects 0 or 1");
			return v->asInt() == 1;
		};
		const bool splitControls = node->attribute("splitPower") || node->attribute("splitOffsetMM") ||
								   node->attribute("splitRotation");
		bool specialty = false;
		if (const auto *model = node->attribute("lensModel"))
		{
			if (model->valueType != ValueType::kString)
				throw std::invalid_argument("Expected a string for lensModel");
			const auto name = model->asString();
			specialty = name == "anamorphic" || name == "splitDiopter" || name == "probe";
			if (name != "triplet" && name != "spherical" && !specialty)
				throw std::invalid_argument("Unknown camera lensModel");
			if (name != "splitDiopter" && splitControls)
				throw std::invalid_argument("Split controls require lensModel \"splitDiopter\"");
			TripletLens::Settings lens;
			if (name != "anamorphic" && node->attribute("anamorphicScale"))
				throw std::invalid_argument("anamorphicScale requires the anamorphic lens");
			if (name == "spherical")
			{
				const auto *file = node->attribute("lensFile");
				if (!file || file->valueType != ValueType::kString || file->asString().empty())
					throw std::invalid_argument("Spherical camera requires a lensFile");
				lens.lensFile = FileUtils::resolve(file->asString());
			}
			else if (node->attribute("lensFile"))
				throw std::invalid_argument("Use lensModel \"spherical\" with a lensFile");
			auto read = [&](const char *key, scalar fallback) {
				const auto *a = node->attribute(key);
				if (!a) return fallback;
				if (a->valueType == ValueType::kInt) return scalar(a->asInt());
				if (a->valueType == ValueType::kScalar) return a->asScalar();
				throw std::invalid_argument(std::string("Expected a number for ") + key);
			};
			lens.ghosts = flag("lensGhosts", false);
			lens.anamorphicScale = read("anamorphicScale", 1);
			if (specialty)
			{
				if (node->attribute("pupilSampling") || read("stopZMM", 0) != 0)
					throw std::invalid_argument("Specialty lenses use a fixed rear stop");
				lens.specialty = name;
				lens.sensorWidth = name == "probe" ? 6 : 24;
				lens.stopDiameter = name == "probe" ? 1.4 : 3;
				// Fixed gains near unit on-axis throughput for the nominal
				// straight seven-blade stop. Refocusing never changes gain.
				lens.exposure = name == "probe" ? 4500 : name == "anamorphic" ? 545 : 423;
				lens.splitPower = read("splitPower", lens.splitPower);
				lens.splitOffset = read("splitOffsetMM", lens.splitOffset);
				lens.splitRotation = read("splitRotation", lens.splitRotation);
			}
			else if (lens.ghosts)
				throw std::invalid_argument("Lens ghosts require a specialty lens");
			lens.mmPerUnit = read("lensMmPerUnit", lens.mmPerUnit);
			lens.sensorWidth = read("sensorWidthMM", lens.sensorWidth);
			lens.stopDiameter = read("stopDiameterMM", lens.stopDiameter);
			lens.stopZ = read("stopZMM", 0);
			if (const auto *sampling = node->attribute("pupilSampling"))
			{
				if (sampling->valueType != ValueType::kString ||
					(sampling->asString() != "guided" && sampling->asString() != "full"))
					throw std::invalid_argument("Expected pupilSampling guided or full");
				lens.fullPupil = sampling->asString() == "full";
			}
			lens.rotation = read("bladeRotation", lens.rotation);
			lens.bladeCurvature = read("bladeCurvature", lens.bladeCurvature);
			lens.exposure = read("sensorGain", lens.exposure);
			const auto blades = read("apertureBlades", lens.blades);
			if (!(blades >= 0 && blades <= 64 && std::floor(blades) == blades))
				throw std::invalid_argument("Expected an integer apertureBlades from 0 to 64");
			lens.blades = static_cast<unsigned>(blades);
			m_camera->setTriplet(lens);
		}
		else if (node->attribute("lensFile") || node->attribute("stopZMM") || node->attribute("pupilSampling") ||
				 node->attribute("lensGhosts") || node->attribute("anamorphicScale") || splitControls)
			throw std::invalid_argument("Missing lensModel for physical camera settings");
		m_camera->setSpectralTransport(flag("spectralTransport", specialty));
		node->bind(m_camera);
	}
}

static int paletteOf(const Node &node, int fallback = 15, const char *field = "palette")
{
	const auto *value = node.attribute(field);
	if (!value) return fallback;
	if (value->valueType != ValueType::kInt || value->asInt() < 0 || value->asInt() >= 25)
		throw std::invalid_argument(std::string(field) + " must be an integer from 0 to 24");
	return value->asInt();
}

static Grid::Fractal readFractal(Node &node)
{
	Grid::Fractal result;
	for (const auto &attr : node.attributes())
	{
		const auto &key = attr.first;
		const auto &value = attr.second;
		const auto integer = [&]() {
			if (value.valueType != ValueType::kInt)
				throw std::invalid_argument("vxFractal " + key + " requires an integer");
			return value.asInt();
		};
		const auto number = [&]() {
			if (value.valueType != ValueType::kScalar && value.valueType != ValueType::kInt)
				throw std::invalid_argument("vxFractal " + key + " requires a number");
			return node.getScalar(key);
		};
		if (key == "center")
		{
			if (value.valueType != ValueType::kVector3d)
				throw std::invalid_argument("vxFractal center requires three coordinates");
			result.center = value.asVector3d();
		}
		else if (key == "width") result.width = number();
		else if (key == "growth")
		{
			const int sign = integer();
			if (sign != 1 && sign != -1)
				throw std::invalid_argument("vxFractal growth must be 1 or -1");
			result.positive = sign > 0;
		}
		else if (key == "operation")
		{
			if (value.valueType != ValueType::kString ||
				(value.asString() != "add" && value.asString() != "subtract"))
				throw std::invalid_argument("vxFractal operation must be add or subtract");
			result.subtract = value.asString() == "subtract";
		}
		else if (key == "roll") result.roll = number();
		else if (key == "depth") result.depth = number();
		else if (key == "noiseRelief") result.noiseRelief = number();
		else if (key == "orbitRelief") result.orbitRelief = number();
		else if (key == "trapRadius") result.trapRadius = number();
		else if (key == "iterations") result.iterations = integer();
		else if (key == "bands") result.bands = integer();
		else if (key == "palette") result.palette = integer();
		else if (key == "rimPalette") result.rimPalette = integer();
		else if (key == "terraces") result.terraces = integer();
		else if (key == "axis")
		{
			const std::string axis = value.valueType == ValueType::kString ? value.asString() : "";
			if (axis != "x" && axis != "y" && axis != "z")
				throw std::invalid_argument("vxFractal axis must be x, y or z");
			result.axis = axis[0] - 'x';
		}
		else if (key == "layerPalette")
		{
			if (value.valueType != ValueType::kString)
				throw std::invalid_argument("vxFractal layerPalette requires a quoted list");
			std::istringstream list(value.asString());
			while (list >> std::ws && !list.eof())
			{
				int index;
				if (!(list >> index))
					throw std::invalid_argument("invalid vxFractal layerPalette entry");
				result.layerPalette.push_back(index);
			}
			if (result.layerPalette.empty())
				throw std::invalid_argument("empty vxFractal layerPalette");
		}
	}
	return result;
}

void Scene::buildGrids()
{
	const auto cuts = m_nodeDB->getNodesByType("vxGridCut");
	for (const auto &cut : cuts)
	{
		const auto *grid = cut->attribute("grid");
		const auto target = grid && grid->valueType == ValueType::kString ?
			m_nodeDB->getNodeByName(grid->asString()) : nullptr;
		if (!target || target->type() != "vxGrid")
			throw std::invalid_argument("vxGridCut requires a named active grid");
		const auto *center = cut->attribute("center");
		const auto *radii = cut->attribute("radii");
		const auto *roll = cut->attribute("roll");
		if (!center || center->valueType != ValueType::kVector3d ||
			!radii || radii->valueType != ValueType::kVector3d ||
			(roll && roll->valueType != ValueType::kInt && roll->valueType != ValueType::kScalar))
			throw std::invalid_argument("vxGridCut requires center, radii and optional numeric roll");
	}
	const auto shapes = m_nodeDB->getNodesByType("vxFractal");
	for (const auto &shape : shapes)
	{
		for (const auto &[key, value] : shape->attributes())
			if (key == "grid" && value.valueType != ValueType::kString)
				throw std::invalid_argument("vxFractal grid must be a quoted name");
		const auto target = m_nodeDB->getNodeByName(shape->getString("grid"));
		if (!target || target->type() != "vxGrid")
			throw std::invalid_argument("vxFractal requires a named active grid");
	}
	for (const auto &node : m_nodeDB->getNodesByType("vxGrid"))
	{
		const auto transform = node->getMatrix("transform");
		const auto size = node->getScalar("size");
		auto grid = std::make_shared<Grid>(transform.origin(), size);

		auto &&shaderNodeName = node->getString("shader");
		auto shaderNode = m_nodeDB->getNodeByName(shaderNodeName);
		if (!shaderNode)
		{
			std::cerr << "shader node name " << shaderNodeName
					  << " does not exist in database." << std::endl;
			static_assert(true);
		}

		grid->setShader(std::static_pointer_cast<Shader>(shaderNode->node()));

		// getColor() is already 0..1; lookup256() would divide by 255 again.
		const auto color = node->getColor("color");
		const auto resolution = (long)node->getInt("resolution");

		// Build the hierarchy only once, after all voxel writers finish.
		grid->createGridData(resolution);
		grid->setTransform(transform);
		for (const auto &attr : node->attributes())
		{
			if (attr.first == "bevelRadius")
				grid->setBevelRadius(node->getScalar("bevelRadius"));
			else if (attr.first == "studs")
				grid->setStuds(node->getScalar("studs") != 0);
			else if (attr.first == "blockVariation" || attr.first == "circleStrength")
			{
				if (attr.second.valueType != ValueType::kScalar && attr.second.valueType != ValueType::kInt)
					throw std::invalid_argument(attr.first + " must be a number from 0 to 1");
				if (attr.first == "blockVariation")
					grid->setBlockVariation(node->getScalar(attr.first));
				else
					grid->setCircleStrength(node->getScalar(attr.first));
			}
			else if (attr.first == "circlePattern")
			{
				if (attr.second.valueType != ValueType::kString)
					throw std::invalid_argument("circlePattern must be a quoted name");
				const auto &pattern = attr.second.asString();
				if (pattern == "rings")
					grid->setCirclePattern(CirclesMap::Pattern::Rings);
				else if (pattern == "disk")
					grid->setCirclePattern(CirclesMap::Pattern::Disk);
				else if (pattern == "rim")
					grid->setCirclePattern(CirclesMap::Pattern::Rim);
				else
					throw std::invalid_argument("circlePattern must be rings, disk or rim");
			}
		}

		grid->setColor(color);
		m_grids.emplace_back(grid);
		m_geometries.emplace_back(grid);
		m_accel->addVisible(grid);

		const auto palette = paletteOf(*node);
		std::string fill;
		for (const auto &attr : node->attributes())
		{
			if (attr.first == "fill")
			{
				fill = attr.second.asString();
			}
		}

		// The ground fill lives below y=-0.57, under the demo floor. A grid
		// that asks for a sphere gets a ball of voxels around its own center.
		auto hasAttr = [&](const std::string &name) {
			for (const auto &attr : node->attributes())
			{
				if (attr.first == name)
				{
					return true;
				}
			}
			return false;
		};

		scalar floorY = scalar(-1.0e20);
		if (fill == "box")
			grid->fill(palette);
		else if (fill == "sphere")
		{
			grid->createSphere(transform.origin(), size * scalar(0.42), paletteOf(*node, 14));
		}
		else if (fill == "cave")
		{
			// Room around the statue cluster, and a mouth aimed at the camera
			// so the lens sits in empty space and looks in.
			const v3s roomMin = hasAttr("roomMin") ? node->getVector3d("roomMin")
												   : v3s(-2.4, -0.62, -2.9);
			const v3s roomMax = hasAttr("roomMax") ? node->getVector3d("roomMax")
												   : v3s(3.3, 2.3, 2.7);
			const v3s mouth = hasAttr("mouth") ? node->getVector3d("mouth")
											   : v3s(-4.4, 0.2, -4.4);
			const scalar mouthRadius =
				hasAttr("mouthRadius") ? node->getScalar("mouthRadius") : scalar(1.6);
			const scalar skylightRadius = hasAttr("skylightRadius")
											 ? node->getScalar("skylightRadius")
											 : scalar(12.0);
			if (hasAttr("floorY"))
			{
				floorY = node->getScalar("floorY");
			}
			grid->fillCave(roomMin, roomMax, mouth, mouthRadius, skylightRadius, palette,
						   floorY);
		}
		else if (fill != "mesh")
		{
			grid->createGround(-0.63, 2);
			grid->createRandom(.1, -0.62);
			grid->createRandom(.09, -0.60);
			grid->createRandom(.03, -0.59);
			grid->createRandom(.01, -0.57);
			grid->legolizeColors();
		}

		if (hasAttr("noiseScale"))
		{
			const scalar scale = node->getScalar("noiseScale");
			const scalar carve = hasAttr("noiseCarve") ? node->getScalar("noiseCarve") : 0.32;
			const scalar add = hasAttr("noiseAdd") ? node->getScalar("noiseAdd") : 0.78;
			grid->applyNoise(scale, carve, add, palette, floorY);
		}

		// Build the architecture first. Neither the carve nor the noise may
		// erase a sculpture added to the resulting empty space.
		for (const auto &nodeGeo : m_nodeDB->getNodesByType("vxGridGeometry"))
		{
			std::string target;
			for (const auto &attr : nodeGeo->attributes())
				if (attr.first == "grid")
					target = attr.second.asString();
			if (!target.empty() && target != node->name())
				continue;
			const auto path = FileUtils::resolve(nodeGeo->getString("filePath"));
			const auto transform = nodeGeo->getMatrix("transform");

			auto grid_geo = std::make_shared<TriangleMesh>();
			grid_geo->setTransform(transform);
			PLYImporter plyReader(grid_geo);
			if (plyReader.processPLYFile(path, TriangleMesh::Use::Voxelization))
				grid->addGeometry(grid_geo, paletteOf(*nodeGeo));
		}

		const auto interior = paletteOf(*node, -1, "interiorPalette");
		if (interior >= 0)
			grid->fillEnclosed(static_cast<unsigned char>(interior));

		for (const auto &shape : shapes)
		{
			if (shape->getString("grid") == node->name())
				grid->addFractal(readFractal(*shape));
		}

		if (hasAttr("fillColumns") && node->getInt("fillColumns") != 0)
			grid->fillColumns();
		for (const auto &cut : cuts)
			if (cut->getString("grid") == node->name())
				grid->carveEllipsoid(cut->getVector3d("center"), cut->getVector3d("radii"),
									 cut->attribute("roll") ? cut->getScalar("roll") : 0);
		if (hasAttr("grounded") && node->getInt("grounded") != 0)
			grid->keepGrounded();

		auto na = grid->numActiveVoxels();
		auto totals = grid->getNumberOfVoxels();
		std::cout << "Number of active voxels " << na << " of " << totals
				  << std::endl;
		node->bind(grid);
	}

	// After the cave and its noise exist, drop each mesh onto the voxel
	// surface under it. The shift is the measured stud top, not a fixed y.
	std::shared_ptr<Grid> ground;
	for (const auto &grid : m_grids)
	{
		if (grid->size() < 8)
		{
			continue;
		}
		if (!ground || grid->size() > ground->size())
		{
			ground = grid;
		}
	}
	if (!ground)
	{
		return;
	}

	struct Seat
	{
		TriangleMesh *mesh;
		scalar minY;
		scalar floor;
		bool found;
	};
	std::vector<Seat> seats;
	std::vector<scalar> foundFloors;
	for (const auto &geo : m_geometries)
	{
		auto *mesh = dynamic_cast<TriangleMesh *>(geo.get());
		// Seat imported props only. Generated terrain has its own datum and
		// must not move when another part of the scene uses a voxel grid.
		if (!mesh || mesh->constructionPath().empty() || mesh->triangleCount() == 0 || !mesh->boundingBox())
		{
			continue;
		}
		const auto &bb = *mesh->boundingBox();
		scalar floor = 0;
		const bool found = ground->floorUnder(bb.minX(), bb.maxX(), bb.minZ(),
											   bb.maxZ(), bb.minY(), floor);
		seats.push_back({mesh, bb.minY(), floor, found});
		if (found)
		{
			foundFloors.push_back(floor);
		}
	}
	scalar groupFloor = std::numeric_limits<scalar>::quiet_NaN();
	if (!foundFloors.empty())
	{
		std::sort(foundFloors.begin(), foundFloors.end());
		groupFloor = foundFloors[foundFloors.size() / 2];
	}
	for (const auto &seat : seats)
	{
		scalar floor = seat.floor;
		const char *how = "local";
		if (!seat.found)
		{
			floor = groupFloor;
			how = "group";
		}
		if (!(floor == floor))
		{
			std::cout << "seat skip " << seat.mesh->constructionPath() << std::endl;
			continue;
		}
		const scalar dy = floor - seat.minY;
		if (std::fabs(dy) < scalar(1e-4))
		{
			std::cout << "seat flush " << seat.mesh->constructionPath() << std::endl;
			continue;
		}
		if (std::fabs(dy) > scalar(0.35))
		{
			std::cout << "seat refused " << dy << " " << how << " "
					  << seat.mesh->constructionPath() << std::endl;
			continue;
		}
		seat.mesh->translate(v3s(0.0, dy, 0.0));
		std::cout << "seat " << dy << " " << how << " " << seat.mesh->constructionPath()
				  << std::endl;
	}
}

void Scene::buildDomes()
{
	for (const auto &node : m_nodeDB->getNodesByType("vxDome"))
	{
		auto imageNodeName = node->getString("imageNode");
		auto imageLightNode = node->getString("lightImageNode");

		auto dome = createDome(imageNodeName, imageLightNode);
		dome->setRadius(node->getScalar("radius"));

		// Optional attributes, they keep the neutral default when missing.
		for (const auto &attr : node->attributes())
		{
			if (attr.first == "intensity")
			{
				dome->setIntensity(node->getScalar("intensity"));
			}
			else if (attr.first == "yaw")
			{
				dome->setYawDegrees(node->getScalar("yaw"));
			}
			else if (attr.first == "lightClamp")
			{
				dome->setLightClamp(node->getScalar("lightClamp"));
			}
		}
		node->bind(dome);
		dome->prepareSun();
	}
}

void Scene::buildPlanes()
{
	for (const auto &node : m_nodeDB->getNodesByType("vxPlane"))
	{
		const auto planeTypeName = node->getString("planeType");
		Plane::type planeType = Plane::type::kFree;
		if (planeTypeName == "X"s || planeTypeName == "x"s)
		{
			planeType = Plane::type::kX;
		}
		else if (planeTypeName == "Y"s || planeTypeName == "y"s)
		{
			planeType = Plane::type::kY;
		}
		else if (planeTypeName == "Z"s || planeTypeName == "z"s)
		{
			planeType = Plane::type::kZ;
		}
		auto plane = createPlane(planeType);

		// getColor() is already 0..1; lookup256() would crush the ground to black.
		plane->setColor(node->getColor("color"));

		plane->setPointA(node->getVector3d("pointA"));
		plane->setPointB(node->getVector3d("pointB"));
		plane->setPointC(node->getVector3d("pointC"));

		plane->setX(node->getScalar("x"));
		plane->setY(node->getScalar("y"));
		plane->setZ(node->getScalar("z"));

		auto &&shaderNodeName = node->getString("shader");
		auto shaderNode = m_nodeDB->getNodeByName(shaderNodeName);
		if (shaderNode)
		{
			plane->setShader(
				std::static_pointer_cast<Shader>(shaderNode->node()).get());
		}

		node->bind(plane);
	}
}

void Scene::buildCylinders()
{
	for (const auto &node : m_nodeDB->getNodesByType("vxCylinder"))
	{
		const auto transform = node->getMatrix("transform");

		auto cylinderGeo = createCylinder();

		// getColor() is already 0..1; lookup256() would divide by 255 again.
		cylinderGeo->setColor(node->getColor("color"));

		auto &&shaderNodeName = node->getString("shader");
		auto shaderNode = m_nodeDB->getNodeByName(shaderNodeName);
		if (!shaderNode)
		{
			std::cerr << "shader node name " << shaderNodeName
					  << " does not exist in database." << std::endl;

			static_assert(true);
		}

		cylinderGeo->setShader(
			std::static_pointer_cast<Shader>(shaderNode->node()));
		cylinderGeo->setTransform(transform);

		auto radius = node->getScalar("radius");
		auto height = node->getScalar("height");

		cylinderGeo->setRadius(radius);
		cylinderGeo->setHeight(height);
		for (const auto &attr : node->attributes())
			if (attr.first == "bevelRadius")
				cylinderGeo->setBevelRadius(node->getScalar("bevelRadius"));

		cylinderGeo->boundingBox()->applyTransform(transform);
		m_geometries.emplace_back(cylinderGeo);
		m_accel->addVisible(cylinderGeo);

		node->bind(cylinderGeo);
	}
}

static void configureGlass(Node &node, Visible &object)
{
	if (const auto *attr = node.attribute("glassAbsorption"))
	{
		if (attr->valueType != ValueType::kVector3d)
			throw std::invalid_argument("Expected RGB glassAbsorption on " + node.name());
		const auto sigma = attr->asVector3d();
		for (const auto s : {sigma.x(), sigma.y(), sigma.z()})
			if (s < 0 || !std::isfinite(s))
				throw std::invalid_argument("Invalid glassAbsorption on " + node.name());
		const auto sh = object.shader();
		if (!sh || sh->ggx() || sh->microfracture() ||
			!(sh->ior() > 0) || !std::isfinite(sh->ior()) ||
			!(sh->exteriorIor() > 0) || !std::isfinite(sh->exteriorIor()))
			throw std::invalid_argument("Expected dielectric shader with positive indices on " + node.name());
		if (object.type() == VisibleType::kSemitransparent)
			throw std::invalid_argument("glassAbsorption conflicts with shadowTransmit on " + node.name());
		object.setGlassAbsorption(sigma);
	}
}

void Scene::buildSpheres()
{
	for (const auto &node : m_nodeDB->getNodesByType("vxSphere"))
	{
		const auto transform = node->getMatrix("transform");

		auto sphereGeo = createSphere();

		// getColor() is already 0..1; lookup256() would divide by 255 again.
		sphereGeo->setColor(node->getColor("color"));

		auto &&shaderNodeName = node->getString("shader");
		auto shaderNode = m_nodeDB->getNodeByName(shaderNodeName);
		if (!shaderNode)
		{
			std::cerr << "shader node name " << shaderNodeName
					  << " does not exist in database." << std::endl;

			static_assert(true);
		}

		sphereGeo->setShader(std::static_pointer_cast<Shader>(shaderNode->node()));
		sphereGeo->setTransform(transform);

		auto radius = node->getScalar("radius");

		sphereGeo->setRadius(radius);
		if (const auto *transmit = node->attribute("shadowTransmit"))
		{
			if (transmit->valueType != ValueType::kInt ||
				(transmit->asInt() != 0 && transmit->asInt() != 1))
				throw std::invalid_argument("shadowTransmit must be 0 or 1 on " + node->name());
			if (transmit->asInt() == 1)
				sphereGeo->setType(VisibleType::kSemitransparent);
		}
		configureGlass(*node, *sphereGeo);

		m_geometries.emplace_back(sphereGeo);
		m_accel->addVisible(sphereGeo);

		node->bind(sphereGeo);
	}
}

void Scene::buildFractureClouds()
{
	for (const auto &node : m_nodeDB->getNodesByType("vxFractureCloud"))
	{
		const auto *file = node->attribute("filePath");
		if (!file || file->valueType != ValueType::kString || file->asString().empty())
			throw std::invalid_argument("Missing fracture filePath on " + node->name());

		std::vector<v3s> points;
		std::vector<v3s> normals;
		if (!FractureImporter::readPoints(FileUtils::resolve(node->getString("filePath")), points,
										  &normals))
			throw std::invalid_argument("Could not import fracture points from " + node->name());

		auto cloud = std::make_shared<FractureCloud>();
		if (const auto *matrix = node->attribute("transform"))
		{
			if (matrix->valueType != ValueType::kMatrix44)
				throw std::invalid_argument("Expected a fracture transform on " + node->name());
			cloud->setTransform(matrix->asMatrix44());
		}
		if (node->attribute("color"))
			cloud->setColor(node->getColor("color"));
		if (node->attribute("radius"))
			cloud->setRadius(node->getScalar("radius"));
		if (node->attribute("minDistance"))
			cloud->setMinDistance(node->getScalar("minDistance"));
		if (node->attribute("hostRadius"))
		{
			const auto center = node->attribute("hostCenter") ? node->getVector3d("hostCenter")
															  : cloud->transform().origin();
			const scalar fill = node->attribute("hostFill") ? node->getScalar("hostFill") : scalar(0.78);
			cloud->setHost(center, node->getScalar("hostRadius"), fill);
		}

		auto &&shaderNodeName = node->getString("shader");
		auto shaderNode = m_nodeDB->getNodeByName(shaderNodeName);
		if (!shaderNode)
			throw std::invalid_argument("Unknown fracture shader on " + node->name());
		cloud->setShader(std::static_pointer_cast<Shader>(shaderNode->node()));
		cloud->setType(VisibleType::kSemitransparent);
		cloud->setPoints(std::move(points), std::move(normals));

		std::cout << "Fracture cloud " << node->name() << ": " << cloud->pointCount()
				  << " spheres of radius " << cloud->radius() << std::endl;

		m_geometries.emplace_back(cloud);
		m_accel->addVisible(cloud);
		node->bind(cloud);
	}
}

const MeshInstance *Scene::sandSupport(const TriangleMesh *bed) const
{
	const auto it = m_sandSupports.find(bed);
	return it == m_sandSupports.end() ? nullptr : it->second;
}

void Scene::buildGeometries(unsigned workers)
{
	m_meshLights = {};
	m_sandSupports.clear();
	m_sandAccel.reset();
	std::unordered_map<std::string, vxTriangleMeshHandle> prototypes;
	auto material = [&](const vxNodeHandle &node, const std::shared_ptr<Visible> &object) {
		if (node->attribute("subsurfaceBed") && node->type() != "vxInstance")
			throw std::invalid_argument(node->name() + ": subsurfaceBed belongs on vxInstance");
		if (const auto *color = node->attribute("color"))
		{
			if (color->valueType != ValueType::kVector3d)
				throw std::invalid_argument("Expected RGB color on " + node->name());
			object->setColor(node->getColor("color"));
		}
		if (const auto *shader = node->attribute("shader"))
		{
			if (shader->valueType != ValueType::kString)
				throw std::invalid_argument("Expected a shader name on " + node->name());
			const auto ref = m_nodeDB->getNodeByName(shader->asString());
			if (!ref || ref->type() != "vxShader" || !ref->node())
				throw std::invalid_argument("Unknown shader on " + node->name() + ": " + shader->asString());
			object->setShader(std::static_pointer_cast<Shader>(ref->node()));
		}
	};
	auto mapped = [](const std::shared_ptr<Shader> &shader) {
		return shader && (shader->albedoMap || shader->roughnessMap);
	};

	for (const auto &node : m_nodeDB->getNodesByType("vxGeometry"))
	{
		bool prototype = false;
		if (const auto *flag = node->attribute("prototype"))
		{
			if (flag->valueType != ValueType::kInt || (flag->asInt() != 0 && flag->asInt() != 1))
				throw std::invalid_argument("prototype must be 0 or 1 on " + node->name());
			prototype = flag->asInt() == 1;
		}
		const auto *file = node->attribute("filePath");
		if (!file || file->valueType != ValueType::kString || file->asString().empty())
			throw std::invalid_argument("Missing mesh filePath on " + node->name());
		const auto path = FileUtils::resolve(node->getString("filePath"));
		const auto *matrix = node->attribute("transform");
		if (matrix && matrix->valueType != ValueType::kMatrix44)
			throw std::invalid_argument("Expected a mesh transform on " + node->name());
		const auto transform = matrix ? matrix->asMatrix44() : Matrix44::identity44;
		if (prototype && !transform.isEquivalent(Matrix44::identity44, 0))
			throw std::invalid_argument("Place transforms on vxInstance nodes for " + node->name());
		const auto *emission = node->attribute("emission");
		if (emission && (prototype || emission->valueType != ValueType::kVector3d))
			throw std::invalid_argument("emission requires linear RGB on a non-prototype mesh: " + node->name());
		const auto *depth = node->attribute("emissionOpticalDepth");
		if (depth && (!emission || depth->valueType != ValueType::kVector3d))
			throw std::invalid_argument("emissionOpticalDepth requires emission and RGB depth on " + node->name());
		const auto *facing = node->attribute("emissionFacing");
		if (facing && (!emission || facing->valueType != ValueType::kVector3d))
			throw std::invalid_argument("emissionFacing requires emission and RGB strengths on " + node->name());
		std::optional<ThermalLayer> layer;
		if (const auto *field = node->attribute("emissionLayer"))
		{
			if (!emission || field->valueType != ValueType::kVector3d)
				throw std::invalid_argument("emissionLayer requires emission, two temperatures and optical depth");
			const auto v = field->asVector3d();
			layer.emplace(v.x(), v.y(), v.z());
		}
		const auto *interior = node->attribute("interiorEmission");
		const auto *pathLength = node->attribute("emissionMeanFreePath");
		const auto *scale = node->attribute("emissionCurvatureScale");
		if (scale && (!interior || (scale->valueType != ValueType::kScalar && scale->valueType != ValueType::kInt) ||
				!(node->getScalar("emissionCurvatureScale") > 0)))
			throw std::invalid_argument("emissionCurvatureScale needs interiorEmission and a positive length");
		if ((interior || pathLength) && (!emission || !interior || !pathLength ||
				interior->valueType != ValueType::kVector3d ||
				(pathLength->valueType != ValueType::kInt && pathLength->valueType != ValueType::kScalar)))
			throw std::invalid_argument("interiorEmission needs RGB, emission and emissionMeanFreePath on " + node->name());
		const v3s source = interior ? interior->asVector3d() : v3s::zero;

		// Prototypes never enter the scene BVH or the automatic grid seating pass.
		auto geo = prototype ? std::make_shared<TriangleMesh>() : createGeometry(path, transform);
		if (prototype) geo->setConstructionPath(path);
		const bool emits = emission && (emission->asVector3d() != v3s::zero || source != v3s::zero);
		const bool glass = node->attribute("glassAbsorption") != nullptr;
		if (glass && (emission || node->attribute("smoothAngle") ||
					  node->attribute("shadowTransmit")))
			throw std::invalid_argument("Polished glass needs a flat-shaded solid on " + node->name());
		if (geo->triangleCount() && (emits || glass || geo->windingVisibility()))
			throw std::invalid_argument("Duplicate glass or emissive mesh placement: " + node->name());
		if (emits || glass)
			geo->setWindingVisibility();
		material(node, geo);
		configureGlass(*node, *geo);
		for (const auto &attr : node->attributes())
			if (attr.first == "smoothAngle")
				geo->setSmoothAngle(node->getScalar("smoothAngle"));
		if (!geo->triangleCount())
		{
			PLYImporter reader(geo);
			if (!reader.processPLYFile(path) || !geo->triangleCount())
			{
				if (prototype || emission || glass || mapped(geo->shader()))
					throw std::invalid_argument("Cannot load mesh " + path);
				continue;
			}
			geo->updateBoundingBox();
		}
		if (glass)
			geo->validateSolid();
		if (mapped(geo->shader()) && !geo->uvsCount())
			throw std::invalid_argument("Textured mesh needs vertex UVs in " + path);
		if (emission)
			m_meshLights.add(*geo, Color(emission->asVector3d()), depth ? depth->asVector3d() : v3s::zero,
							 Color(source), facing ? facing->asVector3d() : v3s::zero, std::move(layer));
		if (interior)
			geo->prepareInteriorEmission(node->getScalar("emissionMeanFreePath"), workers,
										 scale ? node->getScalar("emissionCurvatureScale") : 0);
		if (prototype) prototypes.emplace(node->name(), geo);
		node->bind(geo);
	}

	for (const auto &node : m_nodeDB->getNodesByType("vxHeightField"))
	{
		auto mesh = buildHeightField(*node);
		material(node, mesh);
		m_accel->addVisible(mesh);
		m_geometries.emplace_back(mesh);
		m_triangleMeshes.emplace_back(mesh);
		node->bind(mesh);
	}

	const auto instances = m_nodeDB->getNodesByType("vxInstance");
	for (const auto &node : instances)
	{
		if (node->attribute("glassAbsorption"))
			throw std::invalid_argument("Set glassAbsorption on the mesh prototype");
		if (node->attribute("emission") || node->attribute("emissionOpticalDepth") ||
			node->attribute("interiorEmission") || node->attribute("emissionMeanFreePath") ||
			node->attribute("emissionCurvatureScale") || node->attribute("emissionFacing") ||
			node->attribute("emissionLayer"))
			throw std::invalid_argument("emission is only supported on standalone vxGeometry");
		const auto *source = node->attribute("source");
		const auto *matrix = node->attribute("transform");
		if (!source || source->valueType != ValueType::kString ||
			!matrix || matrix->valueType != ValueType::kMatrix44)
			throw std::invalid_argument("vxInstance needs a source and transform on " + node->name());
		const auto found = prototypes.find(source->asString());
		if (found == prototypes.end())
			throw std::invalid_argument("Unknown mesh prototype " + source->asString() + " on " + node->name());
		const auto &mesh = found->second;
		if (mesh->glassAbsorption() && (node->attribute("shader") || node->attribute("shadowTransmit")))
			throw std::invalid_argument("Glass instances inherit the dielectric from their prototype");
		auto instance = std::make_shared<MeshInstance>(mesh, matrix->asMatrix44());
		material(node, instance);
		const auto shader = instance->shader();
		if (const auto *beds = node->attribute("subsurfaceBed"))
		{
			if (beds->valueType != ValueType::kString || !shader || !shader->ggx() ||
				!shader->ggx()->roughBoundary)
				throw std::invalid_argument(node->name() + ": subsurfaceBed requires mesh names and roughBoundary");
			std::istringstream names(beds->asString());
			std::string name;
			if (!(names >> name))
				throw std::invalid_argument(node->name() + ": empty subsurfaceBed");
			do
			{
				const auto ref = m_nodeDB->getNodeByName(name);
				if (!ref || !ref->node() || prototypes.count(name) ||
					(ref->type() != "vxHeightField" && ref->type() != "vxGeometry"))
					throw std::invalid_argument(node->name() + ": invalid subsurfaceBed " + name);
				const auto bed = std::static_pointer_cast<TriangleMesh>(ref->node());
				const auto &supports = instance->subsurfaceBeds();
				if (std::find(supports.begin(), supports.end(), bed) == supports.end())
					instance->addSubsurfaceBed(bed);
			} while (names >> name);
		}
		if (mapped(shader) && !mesh->uvsCount())
			throw std::invalid_argument("Textured instance needs vertex UVs on " + node->name());
		if (shader && shader->ggx() && shader->ggx()->hasCurvature())
			mesh->prepareCurvature();
		m_accel->addVisible(instance);
		m_geometries.emplace_back(instance);
		node->bind(instance);
		if (!shader || !shader->ggx() || !shader->ggx()->subsurfaceSandReturn)
			continue;
		// A surface path can start anywhere on a bed. Its classification
		// must not depend on which participating chip happened to bind first.
		const auto &supports = instance->subsurfaceBeds();
		for (const auto &bed : supports)
		{
			const auto bedShader = bed->shader();
			if (!bedShader || !bedShader->ggx() || !bedShader->ggx()->sandSurfaceTransport)
				continue;
			const auto [entry, added] = m_sandSupports.emplace(bed.get(), instance.get());
			if (!added)
			{
				const auto &known = entry->second->subsurfaceBeds();
				if (!std::is_permutation(known.begin(), known.end(), supports.begin(), supports.end()))
					throw std::invalid_argument(node->name() + ": conflicting subsurfaceBed sets on a shared sand surface");
			}
		}
	}
	if (!m_sandSupports.empty())
	{
		// Query only placements during short flights in the bed. Opaque
		// gravel can block a transfer even when it has no subsurface shader.
		m_sandAccel = AccelStructure::create("bvh");
		for (const auto &node : instances)
			m_sandAccel->addVisible(std::static_pointer_cast<MeshInstance>(node->node()));
		m_sandAccel->updateCache();
	}
	if (!prototypes.empty())
		std::cout << "Mesh prototypes: " << prototypes.size() << ", instances: " << instances.size() << '\n';
}

void Scene::buildClocks()
{
	for (const auto &node : m_nodeDB->getNodesByType("vxClock"))
	{
		Clock::setStart(node->getScalar("start"));
		Clock::setEnd(node->getScalar("end"));
		Clock::setStep(node->getScalar("step"));
	}
}

// GGX nodes can be small. Do not ask Node for missing legacy coefficients.
static std::optional<GgxMaterial> readGgx(const Node &node)
{
	GgxMaterial material;
	scalar octaves = material.roughnessOctaves, seed = material.roughnessSeed;
	scalar bumpOctaves = material.bumpOctaves, bumpSeed = material.bumpSeed;
	scalar albedoOctaves = material.albedoOctaves, albedoSeed = material.albedoSeed;
	bool hasParameters = false;
	bool hasMetallic = false;
	std::string model;
	for (const auto &attribute : node.attributes())
	{
		const auto &name = attribute.first;
		const auto &value = attribute.second;
		auto readNumber = [&](scalar &field, bool impliesGgx = true) {
			if (impliesGgx) hasParameters = true;
			if (value.valueType == ValueType::kScalar)
				field = value.asScalar();
			else if (value.valueType == ValueType::kInt)
				field = value.asInt();
			else
			{
				std::cerr << "Expected a number for " << node.name() << "." << name
						  << ", using its default\n";
				return false;
			}
			return true;
		};
		if (name == "brdf" && value.valueType == ValueType::kString)
			model = value.asString();
		else if (name == "albedoMap" || name == "roughnessMap")
			hasParameters = true;
		else if (name == "roughBoundary" || name == "subsurfaceGuides" ||
				 name == "subsurfaceSandReturn" || name == "sandSurfaceTransport")
		{
			if (value.valueType != ValueType::kInt || (value.asInt() != 0 && value.asInt() != 1))
				throw std::invalid_argument(name + " must be 0 or 1");
			const bool enabled = value.asInt() == 1;
			if (name == "roughBoundary") material.roughBoundary = enabled;
			else if (name == "subsurfaceGuides") material.subsurfaceGuides = enabled;
			else if (name == "subsurfaceSandReturn") material.subsurfaceSandReturn = enabled;
			else material.sandSurfaceTransport = enabled;
			hasParameters = true;
		}
		else if (name == "microfracture")
		{
			// A fracture flag belongs to the legacy scatter shader. It must
			// not by itself turn the node into GGX.
		}
		else if (name == "multipleScattering")
		{
			if (value.valueType != ValueType::kInt || (value.asInt() != 0 && value.asInt() != 1))
				throw std::invalid_argument("multipleScattering must be 0 or 1");
			material.multipleScattering = value.asInt() == 1;
		}
		else if (name == "conductor")
		{
			if (value.valueType == ValueType::kString)
				material.conductor = Conductor::find(value.asString());
			if (!material.conductor)
				throw std::invalid_argument(node.name() + ".conductor must be copper, bronze or gold");
			hasParameters = true;
		}
		else if (name == "sandStain")
		{
			if (value.valueType != ValueType::kString || value.asString() != "limonite")
				throw std::invalid_argument(node.name() + ": sandStain expects limonite");
			material.sandStain = &SandStain::limonite();
			hasParameters = true;
		}
		else if (name == "subsurfaceOptics" || name == "sandOptics")
		{
			const bool chip = name == "subsurfaceOptics";
			const std::string profile = chip ? "veinQuartz" : "quartzQS550";
			if (value.valueType != ValueType::kString || value.asString() != profile)
				throw std::invalid_argument(node.name() + ": " + name + " expects " + profile);
			if (chip) material.subsurfaceOptics = &MineralOptics::veinQuartz();
			else material.sandOptics = &MineralOptics::quartzQS550();
			hasParameters = true;
		}
		else if (name == "subsurfaceAnisotropy" || name == "subsurfaceDensityVariation" ||
				 name == "subsurfaceVeinWidth" || name == "subsurfaceVeinStretch" ||
				 name == "subsurfaceAbsorptionVariation" || name == "subsurfaceScale" ||
				 name == "subsurfaceSeed")
		{
			scalar x;
			auto invalid = [&]() { throw std::invalid_argument(node.name() + ": invalid " + name); };
			if (!readNumber(x) || !std::isfinite(x))
				invalid();
			if (name == "subsurfaceAnisotropy")
			{
				if (std::abs(x) >= 1) invalid();
				material.subsurfaceAnisotropy = x;
			}
			else if (name == "subsurfaceVeinStretch")
			{
				if (x < 1) invalid();
				material.subsurfaceVeinStretch = x;
			}
			else if (name == "subsurfaceScale")
			{
				if (x <= 0) invalid();
				material.subsurfaceScale = x;
			}
			else if (name == "subsurfaceSeed")
			{
				if (x < 0 || x > std::numeric_limits<std::uint32_t>::max() || x != std::floor(x))
					invalid();
				material.subsurfaceSeed = static_cast<std::uint32_t>(x);
			}
			else
			{
				if (x < 0 || x > 1) invalid();
				(name == "subsurfaceVeinWidth" ? material.subsurfaceVeinWidth :
				 name == "subsurfaceDensityVariation" ? material.subsurfaceDensityVariation :
				 material.subsurfaceAbsorptionVariation) = x;
			}
		}
		else if (name == "subsurfaceMeanFreePath")
		{
			auto &path = material.subsurfaceMeanFreePath;
			if (!readNumber(path) || !std::isfinite(path) || path < 0)
				throw std::invalid_argument(node.name() + ": invalid subsurfaceMeanFreePath");
		}
		else if (name == "anisotropy" || name == "anisotropyRotation")
		{
			auto &field = name == "anisotropy" ? material.anisotropy : material.anisotropyRotation;
			if (!readNumber(field) || !std::isfinite(field) ||
				(name == "anisotropy" && std::abs(field) > 1))
				throw std::invalid_argument(node.name() + ": invalid " + name);
		}
		else if (name == "sandGrainSize" || name == "sandGrainRadius" || name == "sandScatterDistance" ||
				 name == "sandQuartzFraction" || name == "sandRelief" || name == "sandSeed")
		{
			scalar x = 0;
			if (!readNumber(x) || !std::isfinite(x) || x < 0 ||
				(name == "sandSeed" && (std::floor(x) != x || x > std::numeric_limits<std::uint32_t>::max())) ||
				((name == "sandQuartzFraction" || name == "sandRelief") && x > 1))
				throw std::invalid_argument(node.name() + ": invalid " + name);
			if (name == "sandGrainSize") material.sandGrainSize = x;
			else if (name == "sandGrainRadius") material.sandGrainRadius = x;
			else if (name == "sandScatterDistance") material.sandScatterDistance = x;
			else if (name == "sandQuartzFraction") material.sandQuartzFraction = x;
			else if (name == "sandRelief") material.sandRelief = x;
			else material.sandSeed = static_cast<std::uint32_t>(x);
		}
		else if (name == "diffuseSigma")
		{
			auto &sigma = material.diffuseSigma;
			if (!readNumber(sigma) || !std::isfinite(sigma) || sigma < 0 || sigma > std::acos(-1.)/2)
				throw std::invalid_argument(node.name() + ": invalid diffuseSigma");
		}
		else if (name == "roughness")
			readNumber(material.roughness);
		else if (name == "metallic")
			hasMetallic = readNumber(material.metallic);
		else if (name == "patinaSpectrum")
		{
			if (value.valueType != ValueType::kString || value.asString() != "usgs")
				throw std::invalid_argument(node.name() + ": patinaSpectrum must be \"usgs\"");
			material.patinaSpectrum = &PatinaReflectance::usgs();
		}
		else if (name == "copperPatina")
		{
			// The conductor selects GGX. A zero control alone must leave a legacy shader alone.
			if (!readNumber(material.copperPatina, false) ||
				!(material.copperPatina >= 0 && material.copperPatina <= 1))
				throw std::invalid_argument(node.name() + ": copperPatina must be in [0,1]");
		}
		else if (name == "ior")
		{
			// IOR is also a legacy dielectric index. It must not by itself
			// turn a glass shader into GGX.
			if (value.valueType == ValueType::kScalar)
				material.ior = value.asScalar();
			else if (value.valueType == ValueType::kInt)
				material.ior = value.asInt();
		}
		else if (name == "roughnessVariation")
			readNumber(material.roughnessVariation);
		else if (name == "roughnessScale")
			readNumber(material.roughnessScale);
		else if (name == "roughnessOctaves")
			readNumber(octaves);
		else if (name == "roughnessSeed")
			readNumber(seed);
		else if (name == "bumpStrength")
			readNumber(material.bumpStrength);
		else if (name == "bumpScale")
			readNumber(material.bumpScale);
		else if (name == "bumpOctaves")
			readNumber(bumpOctaves);
		else if (name == "bumpSeed")
			readNumber(bumpSeed);
		else if (name == "albedoVariation")
			readNumber(material.albedoVariation);
		else if (name == "albedoScale")
			readNumber(material.albedoScale);
		else if (name == "albedoOctaves")
			readNumber(albedoOctaves);
		else if (name == "albedoSeed")
			readNumber(albedoSeed);
		else if (name == "curvatureStrength")
			readNumber(material.curvatureStrength);
		else if (name == "curvatureScale")
			readNumber(material.curvatureScale);
		else if (name == "curvatureVariation")
			readNumber(material.curvatureVariation);
		else if (name == "curvatureRoughness")
			readNumber(material.curvatureRoughness);
		else if (name == "curvatureMetallic")
			readNumber(material.curvatureMetallic);
		else if (name == "subsurfaceVeinColor")
		{
			if (value.valueType != ValueType::kVector3d)
				throw std::invalid_argument("Expected RGB subsurfaceVeinColor on " + node.name());
			const auto rgb = value.asVector3d();
			for (const auto channel : {rgb.x(), rgb.y(), rgb.z()})
				if (!(channel >= 0 && channel <= 255))
					throw std::invalid_argument("subsurfaceVeinColor expects 0..255 on " + node.name());
			material.subsurfaceVeinColor = Color(rgb / 256.0);
			hasParameters = true;
		}
		else if (name == "albedoColor" || name == "edgeColor" || name == "cavityColor")
		{
			hasParameters = true;
			if (value.valueType == ValueType::kVector3d)
			{
				auto &pigment = name == "edgeColor" ? material.edgeColor :
								name == "cavityColor" ? material.cavityColor : material.albedoColor;
				pigment = Color(value.asVector3d() / 256.0);
			}
			else
				std::cerr << "Expected RGB for " << node.name() << "." << name
						  << ", ignoring the pigment\n";
		}
	}
	if (material.sandStain && !material.sandOptics)
		throw std::invalid_argument(node.name() + ": sandStain requires sandOptics");
	if (node.attribute("sandStainMap") || node.attribute("sandStainOrigin") || node.attribute("sandStainSize"))
	{
		const auto *path = node.attribute("sandStainMap");
		const auto *origin = node.attribute("sandStainOrigin"), *size = node.attribute("sandStainSize");
		if (!material.sandStain || !path || path->valueType != ValueType::kString || path->asString().empty() ||
			!origin || origin->valueType != ValueType::kVector2d || !size || size->valueType != ValueType::kVector2d)
			throw std::invalid_argument(node.name() +
				": expected sandStain, sandStainMap, sandStainOrigin X Z and sandStainSize X Z");
	}
	if (material.subsurfaceOptics || material.sandOptics)
	{
		if ((!model.empty() && model != "ggx" && model != "GGX") ||
			(node.attribute("ior") && material.ior != QuartzPhase::hostIor))
			throw std::invalid_argument(node.name() + ": quartz optics require GGX and IOR 1.542");
		material.ior = QuartzPhase::hostIor;
		if (material.subsurfaceOptics &&
			(!material.roughBoundary || material.hasSand() || material.subsurfaceMeanFreePath ||
			 material.subsurfaceAnisotropy || material.subsurfaceDensityVariation ||
			 material.subsurfaceAbsorptionVariation || material.subsurfaceVeinColor))
			throw std::invalid_argument(node.name() + ": subsurfaceOptics requires roughBoundary and replaces legacy volume controls");
		if (material.sandOptics && (!material.sandSurfaceTransport || material.sandScatterDistance))
			throw std::invalid_argument(node.name() + ": sandOptics requires sandSurfaceTransport and replaces sandScatterDistance");
	}
	if (material.subsurfaceVeinColor && (!(material.subsurfaceVeinWidth > 0) ||
									   !(material.subsurfaceMeanFreePath > 0)))
		throw std::invalid_argument("subsurfaceVeinColor needs vein width and mean free path");
	auto parseSeed = [](scalar x) {
		return static_cast<std::uint32_t>(
			std::clamp(x, 0.0, scalar(std::numeric_limits<std::uint32_t>::max())));
	};
	auto parseOctaves = [](scalar x) {
		return static_cast<unsigned>(std::clamp(x, scalar(1), scalar(GgxMaterial::maxOctaves)));
	};
	material.roughnessOctaves = parseOctaves(octaves);
	material.roughnessSeed = parseSeed(seed);
	material.bumpOctaves = parseOctaves(bumpOctaves);
	material.bumpSeed = parseSeed(bumpSeed);
	material.albedoOctaves = parseOctaves(albedoOctaves);
	material.albedoSeed = parseSeed(albedoSeed);
	if (material.conductor && !hasMetallic)
		material.metallic = 1;
	if ((material.copperPatina > 0 || material.patinaSpectrum) &&
		(material.conductor != Conductor::find("copper") || !(material.albedoScale > 0) ||
		 !std::isfinite(material.albedoScale)))
		throw std::invalid_argument(node.name() + ": copperPatina and patinaSpectrum require copper and a finite positive albedoScale");
	if (material.hasSand() &&
		(material.conductor || material.metallic != 0 || material.curvatureMetallic != 0 ||
		 !std::isfinite(material.ior) || material.ior < 1))
		throw std::invalid_argument(node.name() + ": sand needs a dielectric with IOR >= 1");
	if (material.sandGrainRadius > 0 && (!material.hasSand() || material.sandGrainRadius > .7 * material.sandGrainSize))
		throw std::invalid_argument(node.name() + ": sandGrainRadius requires positive sandGrainSize and cannot exceed 70% of it");
	if (material.sandScatterDistance > 0 && !(material.sandGrainRadius > 0))
		throw std::invalid_argument(node.name() + ": sandScatterDistance requires positive sandGrainRadius");
	if (material.sandSurfaceTransport &&
		(!(material.sandGrainRadius > 0) || material.hasSubsurface() ||
		 (!model.empty() && model != "ggx" && model != "GGX")))
		throw std::invalid_argument(node.name() + ": sandSurfaceTransport requires opaque GGX sand with positive sandGrainRadius");
	if (material.roughBoundary && !material.hasSubsurface())
		throw std::invalid_argument(node.name() + ": roughBoundary requires subsurfaceOptics or a positive subsurfaceMeanFreePath");
	if (material.subsurfaceSandReturn && !material.roughBoundary)
		throw std::invalid_argument(node.name() + ": subsurfaceSandReturn requires roughBoundary");
	if (material.hasSubsurface() &&
		(material.conductor || material.metallic != 0 || material.curvatureMetallic != 0 ||
		 !std::isfinite(material.ior) || material.ior < 1))
		throw std::invalid_argument(node.name() + ": subsurface requires a dielectric with IOR >= 1");
	if (model == "ggx" || model == "GGX" || (model.empty() && hasParameters))
		return material;
	if (material.copperPatina > 0 || material.patinaSpectrum)
		throw std::invalid_argument(node.name() + ": copperPatina and patinaSpectrum require the GGX model");
	return std::nullopt;
}

void Scene::buildShaders()
{
	for (const auto &node : m_nodeDB->getNodesByType("vxShader"))
	{
		auto shader = createShader();
		if (const auto ggx = readGgx(*node))
		{
			shader->setGgx(*ggx);
			if (const auto *path = node->attribute("sandStainMap"))
				shader->sandStainMap = std::make_shared<SandStainMap>(FileUtils::resolve(path->asString()),
					node->attribute("sandStainOrigin")->asVector2d(), node->attribute("sandStainSize")->asVector2d());
			for (const auto &[key, value] : node->attributes())
				if (key == "textureFilter")
				{
					if (value.valueType != ValueType::kString)
						throw std::invalid_argument("textureFilter needs a string");
					const auto mode = value.asString();
					if (mode == "bilinear") shader->textureTaps = 0;
					else if (mode == "trilinear") shader->textureTaps = 1;
					else if (mode == "anisotropic") shader->textureTaps = 16;
					else throw std::invalid_argument("Unknown textureFilter " + mode);
				}
			for (const auto &[key, value] : node->attributes())
			{
				if (key != "albedoMap" && key != "roughnessMap") continue;
				if (value.valueType != ValueType::kString || value.asString().empty())
					throw std::invalid_argument(node->name() + " needs a texture path for " + key);
				const bool color = key == "albedoMap";
				(color ? shader->albedoMap : shader->roughnessMap) =
					std::make_shared<SurfaceTexture>(FileUtils::resolve(value.asString()), color, shader->textureTaps);
			}
			node->bind(shader);
			continue;
		}

		// getColor() is already 0..1; lookup256() would crush these tints.
		shader->setDiffuseColor(node->getColor("diffuseColor"));
		shader->setDiffuseCoeficent(node->getScalar("diffuseCoeficent"));
		shader->setGiCoeficent(node->getScalar("giCoeficent"));
		shader->setGiColorMultiplier(node->getColor("giColorMultiplier"));
		shader->setRayDepth((unsigned int)node->getInt("rayDepth"));
		shader->setReflectionRadius(node->getScalar("reflectionRadius"));
		shader->setReflectionCoefficent(node->getScalar("reflectionCoefficent"));
		shader->setReflectionColorMultiplier(
			node->getColor("reflectionColorMultiplier"));
		shader->setRefractionSamples(
			(unsigned int)node->getInt("refractionSamples"));
		shader->setRefractionRadius(node->getScalar("refractionRadius"));
		shader->setRefractionCoefficent(node->getScalar("refractionCoefficent"));
		shader->setRefractionColorMultiplier(
			node->getColor("refractionColorMultiplier"));
		if (node->attribute("ior"))
			shader->setIor(node->getScalar("ior"));
		if (node->attribute("exteriorIor"))
			shader->setExteriorIor(node->getScalar("exteriorIor"));
		if (const auto *fracture = node->attribute("microfracture"))
		{
			if (fracture->valueType != ValueType::kInt ||
				(fracture->asInt() != 0 && fracture->asInt() != 1))
				throw std::invalid_argument(node->name() + ": microfracture must be 0 or 1");
			shader->setMicrofracture(fracture->asInt() == 1);
			if (shader->microfracture())
			{
				if (!node->attribute("ior"))
					shader->setIor(1);
				if (!(shader->ior() > 0) || !std::isfinite(shader->ior()))
					throw std::invalid_argument(node->name() + ": fracture ior must be positive and finite");
			}
		}
		shader->setSscSamples((unsigned int)node->getInt("sscSamples"));
		shader->setSscRadius(node->getScalar("sscRadius"));
		shader->setSscCoefficent(node->getScalar("sscCoefficent"));
		shader->setSscColorMultiplier(node->getColor("sscColorMultiplier"));

		node->bind(shader);
	}
}

void Scene::updateCache()
{
	// std::cout << " -- Start caching -- " << std::endl;

	{
		ScopedPhase accelBuild(Phase::kAccelBuild);
		m_accel->updateCache();
		if (m_sandAccel) m_sandAccel->updateCache();
	}

	std::for_each(m_grids.begin(), m_grids.end(),
				  [](std::shared_ptr<Grid> g) { g->updateCaches(); });

	for (const auto &mesh : m_triangleMeshes)
	{
		const auto shader = mesh->shader();
		if (shader && shader->ggx() && shader->ggx()->hasCurvature())
			mesh->prepareCurvature();
	}

	std::cout << " -- end of scene processing -- " << std::endl;
}

vxShaderHandle Scene::createShader()
{
	auto lambert = std::make_shared<Lambert>();
	m_shaders.emplace_back(lambert);
	lambert->setScene(this);
	lambert->setLights(&m_lights);
	return lambert;
}

void Scene::setShader(const vxShaderHandle &shader) { m_shader = shader; }
void Scene::setCamera(const std::shared_ptr<Camera> &camera)
{
	m_camera = camera;
}

void Scene::buildDefaultShader()
{
	m_shader = std::make_shared<Lambert>();
	m_shader->setLights(&m_lights);
	m_shader->setScene(this);
}

void Scene::addLight(LightHandle lh)
{
	m_lights.emplace_back(lh);
	lh->setScene(this);
	m_accel->addVisible(lh);
}

AreaLightHandle Scene::createAreaLight()
{
	auto area = std::make_shared<AreaLight>();
	m_areaLights.emplace_back(area);
	addLight(area);
	return area;
}

PointLightHandle Scene::createPointLight()
{
	auto pl1 = std::make_shared<PointLight>();
	m_pointLights.emplace_back(pl1);
	addLight(pl1);
	return pl1;
}

SphereLightHandle Scene::createSphereLight()
{
	auto pl1 = std::make_shared<SphereLight>();
	m_SphereLights.emplace_back(pl1);
	addLight(pl1);
	return pl1;
}

SunLightHandle Scene::createSunLight()
{
	auto pl1 = std::make_shared<SunLight>();
	m_sunLights.emplace_back(pl1);
	addLight(pl1);
	return pl1;
}

IBLightHandle Scene::createIBLight(const std::string &path)
{
	auto ibl1 = std::make_shared<IBLight>(1.0, path);
	m_IBLights.emplace_back(ibl1);
	addLight(ibl1);
	return ibl1;
}

DirectLightHandle Scene::createDirectLight()
{
	auto dl1 = std::make_shared<DirectLight>();
	m_directLights.emplace_back(dl1);
	addLight(dl1);
	return dl1;
}

AmbientLightHandle Scene::createAmbientLight()
{
	auto al1 = std::make_shared<AmbientLight>();
	m_ambientLights.emplace_back(al1);
	addLight(al1);
	return al1;
}

SpotLightHandle Scene::createSpotLight()
{
	auto spot = std::make_shared<SpotLight>();
	m_spotLights.emplace_back(spot);
	addLight(spot);
	return spot;
}

vxDomeHandle Scene::createDome(const std::string &imagePath,
							   const std::string &lightImagePath)
{
	auto imageNode = m_nodeDB->getNodeByName(imagePath);

	if (!imageNode)
	{
		std::cerr << "image node name " << imagePath
				  << " does not exist in database." << std::endl;
		static_assert(true);
	}

	auto image = getImage(imageNode);

	auto lightImageNode = m_nodeDB->getNodeByName(lightImagePath);

	if (!lightImageNode)
	{
		std::cerr << "image node name " << lightImagePath
				  << " does not exist in database." << std::endl;
		static_assert(true);
	}

	auto lightImage = getImage(lightImageNode);

	auto dome = std::make_shared<Dome>(image);
	dome->setLightImage(lightImage);

	m_domes.emplace_back(dome);
	return dome;
}

std::shared_ptr<Plane> Scene::createPlane(Plane::type type)
{
	auto plane = std::make_shared<Plane>(type);
	m_planes.emplace_back(plane);
	return plane;
}

ImageHandle Scene::getImage(const vxNodeHandle &node)
{
	ImageHandle ret;

	if (node->type() != "vxImage"s)
	{
		std::cerr << "Node " << node->name() << " is not an image" << std::endl;
	}

	auto path = FileUtils::resolve(node->getString("imagePath"));
	auto gain = node->getScalar("gain");
	auto gamma = node->getScalar("gamma");

	for (const auto &img : m_bitMaps)
	{
		if (img->path() == path && img->gain() == gain && img->gamma() == gamma)
		{
			ret = img;
		}
	}

	if (!ret)
	{
		std::cerr << "Image with path " << path << " gain " << gain << " and gamma "
				  << gamma << " could not be found" << std::endl;
	}

	return ret;
}

ImageHandle Scene::createImage(const std::string &path, const scalar gain,
							   const scalar gamma)
{
	// looking for previouly opened images.

	auto image = std::make_shared<Image>(path);
	image->setGamma(gamma);
	image->setGain(gain);

	m_bitMaps.emplace_back(image);
	return image;
}

vxTriangleMeshHandle Scene::createGeometry(const std::string &path,
										   const Matrix44 &transform)
{
	// looking for previouly processed meshes.
	for (const auto &geo : m_triangleMeshes)
	{
		if (geo->constructionPath() == path && geo->transform() == transform)
		{
			return geo;
		}
	}

	// auto found = std::find_first_of(m_geometries.begin(), m_geometries.end(),
	//	[&path](vxGeometryHandle g){ return g->constructionPath()==path;});

	auto geo = std::make_shared<TriangleMesh>();
	geo->setTransform(transform);
	geo->setConstructionPath(path);
	m_accel->addVisible(geo);

	m_geometries.emplace_back(geo);
	m_triangleMeshes.emplace_back(geo);

	return geo;
}

CylinderHandle Scene::createCylinder()
{
	auto geo = std::make_shared<Cylinder>();
	return geo;
}

SphereHandle Scene::createSphere()
{
	auto geo = std::make_shared<Sphere>();
	return geo;
}

ImagePropertiesHandle Scene::imageProperties() const { return m_properties; }

void Scene::setImageProperties(const ImagePropertiesHandle &prop)
{
	m_properties = prop;
}

ImagePropertiesHandle Scene::properties() const { return m_properties; }

void Scene::setProperties(const ImagePropertiesHandle &properties)
{
	m_properties = properties;
}

std::shared_ptr<Camera> Scene::camera() const { return m_camera; }

vxDomeHandle Scene::dome() const
{
	if (!m_domes.empty())
		return m_domes[0];

	return vxDomeHandle();
}

bool Scene::throwRay(const Ray &ray) const
{
	Collision col;
	return throwRay(ray, col) == 1;
}

int Scene::domeThrowRay(const Ray &ray, Collision &collide) const
{
	if (!m_domes.empty())
	{
		PERF_COUNT(kDomeLookup);
		m_domes[0]->throwRay(ray, collide);
		return 1;
	}

	return 0;
}

Color Scene::domeDirectLight(const Ray &ray, const Collision &collide) const
{
	if (m_domes.empty() || !m_domes[0]->hasSun())
	{
		return Color::zero;
	}

	const auto &dome = *m_domes[0];
	auto n = collide.normal().unit();
	if (n.dot(ray.direction()) > 0.0)
	{
		n = n.inverted();
	}

	const scalar ndotl = n.dot(dome.sunDirection());
	if (ndotl <= 0.0)
	{
		return Color::zero;
	}

	const Ray shadow(collide.position() + n.small(), dome.sunDirection(),
					 VisionType::kOpaque);
	Collision blocked;
	PERF_COUNT(kRayShadow);
	const bool occluded = throwRay(shadow, blocked) == 1;
	if (vxCompute::PathTrace::enabled())
		vxCompute::PathTrace::visibility(vxCompute::PathTrace::kSun, occluded);
	if (occluded)
	{
		return Color::zero;
	}

	return attenuate(dome.sunIrradiance() * ndotl, shadow);
}

int Scene::domeComputeLight(const Ray &ray, Collision &collide) const
{
	if (!m_domes.empty())
	{
		PERF_COUNT(kDomeLookup);
		m_domes[0]->computeLight(ray, collide);
		return 1;
	}

	return 0;
}

int Scene::throwRay(const Ray &ray, Collision &collide) const
{
	if (!m_heatedAir) return throwStraight(ray, collide);
	traceAir(ray, collide);
	return collide.isValid();
}

int Scene::throwStraight(const Ray &ray, Collision &collide, scalar limit) const
{
	PERF_COUNT(kAccelCast);
	const auto hit = intersectSegment(ray,collide,limit);
	if (hit) PERF_COUNT(kCastHit);
	else PERF_COUNT(kCastMiss);
	return hit;
}

int Scene::intersectSegment(const Ray &ray, Collision &collide, scalar limit) const
{
	collide.setValid(false);
	collide.m_primitiveId = Collision::noPrimitive;
	collide.m_geo = nullptr;
	collide.m_shader = nullptr;
	collide.m_plane = nullptr;

	// Planes first: the closest plane hit is an upper bound for the search in
	// the acceleration structure. The result is the closest of (visible,
	// plane 1, plane 2...), and when two are at the same distance the one that
	// comes first in that list wins, like when the planes were tested last.
	Collision planeBest;
	scalar planeDist = std::numeric_limits<scalar>::max();
	bool planeFound = false;
	for (const auto &plane : m_planes)
	{
		Collision planeHit;
		if (!plane->throwRay(ray, planeHit))
		{
			continue;
		}

		const auto d = planeHit.position().distance(ray.origin());
		if (d > limit) continue;
		if (!planeFound || d < planeDist)
		{
			planeBest = planeHit;
			planeDist = d;
			planeFound = true;
		}
	}

	bool visibleFound = false;
	const bool bounded = std::isfinite(limit);
	const bool found = planeFound || bounded ?
		m_accel->throwRayBounded(ray, collide, std::min(planeDist, limit)) : m_accel->throwRay(ray, collide);
	if (found)
	{
		// The accelerator may only use the bound to prune nodes. A leaf's
		// nearest intersection can lie beyond the end of a visibility chord.
		visibleFound = !bounded || collide.position().distance(ray.origin()) <= limit;
		if (!visibleFound) collide = Collision{};
		else collide.setValid(true);
	}

	if (planeFound &&
		(!visibleFound || planeDist < collide.position().distance(ray.origin())))
	{
		collide = planeBest;
		collide.setValid(true);
	}

	return collide.isValid();
}

bool Scene::hasCollision(const Ray &ray) const
{
	if (m_heatedAir)
	{
		Collision hit;
		traceAir(ray, hit, ray.length());
		return hit.isValid();
	}
	if (m_accel->hasCollision(ray))
	{
		return true;
	}

	for (const auto &plane : m_planes)
	{
		if (plane->hasCollision(ray))
		{
			return true;
		}
	}

	return false;
	/*Collision collide;
	if (m_broadPhase->throwRay(ray, collide))
	{
	  return collide.isValid();
	}

	return false;*/
}

bool Scene::switchAccel(const std::string &name)
{
	auto next = AccelStructure::create(name);
	if (!next)
	{
		return false;
	}

	for (const auto &visible : m_accel->visibles())
	{
		next->addVisible(visible);
	}
	{
		ScopedPhase accelBuild(Phase::kAccelBuild);
		next->updateCache();
	}
	m_accel = std::move(next);
	return true;
}

vxShaderHandle Scene::defaultShader() const { return m_shader; }

std::uint32_t Scene::hitObjectId(const Collision &col) const
{
	if (col.m_geo)
	{
		for (std::uint32_t i = 0; i < m_geometries.size(); ++i)
		{
			if (m_geometries[i].get() == col.m_geo)
			{
				return i + 1;
			}
		}
		return 0x7fffffffu;
	}
	if (col.m_plane)
	{
		for (std::uint32_t i = 0; i < m_planes.size(); ++i)
		{
			if (m_planes[i].get() == col.m_plane)
			{
				return 0x80000000u | i;
			}
		}
		return 0x8000ffffu;
	}
	if (!col.isValid())
	{
		return 0xffffffffu;
	}
	return 0xfffffffeu;
}
} // namespace vxCore
