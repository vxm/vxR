#ifndef VXSCENEMC
#define VXSCENEMC

#include <cstdint>
#include <future>
#include <math.h>
#include <memory>
#include <unordered_map>
#include <vector>

#include "AccelStructure.h"
#include "Camera.h"
#include "Clock.h"
#include "Cylinder.h"
#include "Dome.h"
#include "Grid.h"
#include "GradedRay.h"
#include "Volume.h"
#include "Image.h"
#include "ImageProperties.h"
#include "Light.h"
#include "Matrix44.h"
#include "MeshLights.h"
#include "PLYImporter.h"
#include "Plane.h"
#include "Ray.h"
#include "SceneParser.h"
#include "Shader.h"
#include "FractureCloud.h"
#include "Sphere.h"
#include "TriangleMesh.h"

namespace vxCore {

class MeshInstance;
class HeatedAir;
class Shader;
class Grid;
class Light;
class IBLight;
class AreaLight;
class PointLight;
class SphereLight;
class DirectLight;
class AmbientLight;
class SpotLight;
class Cylinder;

class Scene : public std::enable_shared_from_this<Scene> {
protected:
  bool m_defaultLight = {true};
  bool m_defaultShader = {true};

  std::shared_ptr<SceneParser> m_nodeDB;

  std::vector<vxShaderHandle> m_shaders;
  std::vector<AreaLightHandle> m_areaLights;
  std::vector<IBLightHandle> m_IBLights;
  std::vector<PointLightHandle> m_pointLights;
  std::vector<SphereLightHandle> m_SphereLights;
  std::vector<SunLightHandle> m_sunLights;
  std::vector<DirectLightHandle> m_directLights;
  std::vector<AmbientLightHandle> m_ambientLights;
  std::vector<SpotLightHandle> m_spotLights;

  std::vector<GeometryHandle> m_geometries;
  std::vector<std::shared_ptr<TriangleMesh>> m_triangleMeshes;
  std::vector<std::shared_ptr<Plane>> m_planes;

  std::vector<std::shared_ptr<Light>> m_lights;
  bool m_lightMis = true;

  std::vector<ImageHandle> m_bitMaps;
  std::vector<vxDomeHandle> m_domes;

  vxShaderHandle m_shader = {nullptr};
  std::shared_ptr<Camera> m_camera = {nullptr};

  MeshLights m_meshLights;
  std::shared_ptr<const HeatedAir> m_heatedAir;
  int intersectSegment(const Ray &ray, Collision &hit, scalar limit) const;
  // The scene owns placements and beds. The lookup borrows both.
  std::unordered_map<const TriangleMesh *, const MeshInstance *> m_sandSupports;
  AccelStructureHandle m_sandAccel;
  std::vector<Volume> m_volumes;
  std::vector<std::shared_ptr<Grid>> m_grids;

  std::vector<Camera> m_cameras;
  ImagePropertiesHandle m_properties = {nullptr};

  AccelStructureHandle m_accel;
  // TODO: private and getter setter.
  long long dRays{0};

public:
  ///
  /// \brief vxScene
  /// \param imageProperties
  ///
  Scene(ImagePropertiesHandle imageProperties,
		const std::string &accelName = AccelStructure::defaultName());
  ~Scene() = default;

  ///
  /// \brief build
  /// \param nodeDB
  /// It will register the database and call every build
  /// process for each of specific types.
  void build(std::shared_ptr<SceneParser> nodeDB, unsigned workers = 1);
  ///
  /// \brief buildShaders
  ///
  void buildShaders();

  const MeshLights &meshLights() const { return m_meshLights; }
  void buildHeatedAir();
  const HeatedAir *heatedAir() const { return m_heatedAir.get(); }
  const MeshInstance *sandSupport(const TriangleMesh *bed) const;
  const AccelStructure *sandAccel() const { return m_sandAccel.get(); }
  const std::vector<std::shared_ptr<Light>> &lights() const { return m_lights; }
  void setLightMis(bool mis) { m_lightMis = mis; }
  bool lightMis() const { return m_lightMis; }
  bool hasVolumes() const { return !m_volumes.empty(); }
  bool hasScattering() const
  {
    for (const auto &medium : m_volumes)
      if (medium.scatters()) return true;
    return false;
  }
  Color attenuate(const Color &energy, const Ray &ray,
                  scalar limit = std::numeric_limits<scalar>::infinity()) const
  {
    if (!hasVolumes()) return energy;
    return transmit(energy, ray, limit);
  }
  private:
  Color propagateOrders(const Color &energy, const Ray &ray, scalar limit, int remaining, Color *scattered = nullptr) const;
public:
  // Path segments gather airlight. Shadow connections only lose energy.
  Color propagate(const Color &energy, const Ray &ray,
                  scalar limit = std::numeric_limits<scalar>::infinity(),
                  Color *scattered = nullptr) const;
  Color propagateHit(const Color &energy, const Ray &ray, const Collision &hit) const
  {
    if (!hasVolumes()) return energy;
    return propagate(energy, ray, (hit.position() - ray.origin()).length());
  }
private:
  Color transmit(Color energy, const Ray &ray, scalar limit) const;
public:
  ///
  /// \brief buildClocks
  ///
  void buildClocks();
  ///
  /// \brief buildGeometries
  ///
  void buildGeometries(unsigned workers = 1);
  ///
  /// \brief buildCylinder
  ///
  void buildCylinders();
  ///
  /// \brief buildPlanes
  ///
  void buildPlanes();
  ///
  /// \brief buildDomes
  ///
  void buildDomes();
  ///
  /// \brief buildGrids
  ///
  void buildGrids();
  ///
  /// \brief buildCameras
  ///
  void buildCameras();
  ///
  /// \brief buildLights
  ///
  void buildLights();
  ///
  /// \brief buildImages
  ///
  void buildImages();
  ///
  /// \brief updateCache
  /// After all builds this process will ensure the scene is ready
  /// and optimized for render.
  void updateCache();
  ///
  /// \brief addLight
  /// \param lh
  /// Adds a light to the scene.
  void addLight(LightHandle lh);
  ///
  /// \brief createShader
  /// \return
  ///
  vxShaderHandle createShader();
  ///
  /// \brief imageProperties
  /// \return
  ///
  std::shared_ptr<vxCore::ImageProperties> imageProperties() const;
  ///
  /// \brief setImageProperties
  /// \param imageProperties
  ///
  void setImageProperties(
	  const std::shared_ptr<vxCore::ImageProperties> &imageProperties);
  ///
  /// \brief defaultLight
  /// \return
  ///
  std::shared_ptr<Light> defaultLight() const;
  ///
  /// \brief setLight
  /// \param defaultLight
  ///
  void setLight(const std::shared_ptr<Light> &defaultLight);
  ///
  /// \brief defaultShader
  /// \return
  ///
  vxShaderHandle defaultShader() const;
  ///
  /// \brief setShader
  /// \param defaultShader
  ///
  void setShader(const vxShaderHandle &defaultShader);
  ///
  /// \brief camera
  /// \return
  ///
  std::shared_ptr<Camera> camera() const;
  ///
  /// \brief setCamera
  /// \param defaultCamera
  ///
  void setCamera(const std::shared_ptr<Camera> &defaultCamera);
  ///
  /// \brief properties
  /// \return
  ///
  ImagePropertiesHandle properties() const;
  ///
  /// \brief setProperties
  /// \param properties
  ///
  void setProperties(const ImagePropertiesHandle &properties);
  ///
  /// \brief dome
  /// \return
  ///
  vxDomeHandle dome() const;
  ///
  /// \brief buildDefaultShader
  ///
  void buildDefaultShader();
  ///
  /// \brief createAreaLight
  /// \return
  ///
  AreaLightHandle createAreaLight();
  ///
  /// \brief createPointLight
  /// \return
  ///
  PointLightHandle createPointLight();
  ///
  /// \brief createSphereLight
  /// \return
  ///
  SphereLightHandle createSphereLight();
  ///
  /// \brief createSunLight
  /// \return
  ///
  SunLightHandle createSunLight();
  ///
  /// \brief createDirectLight
  /// \return
  ///
  DirectLightHandle createDirectLight();
  ///
  /// \brief createIBLight
  /// \param path
  /// \return
  ///
  IBLightHandle createIBLight(const std::string &path);
  ///
  /// \brief createAmbientLight
  /// \return
  ///
  AmbientLightHandle createAmbientLight();
  SpotLightHandle createSpotLight();
  ///
  /// \brief createDom
  /// \param path
  /// \return
  ///
  vxDomeHandle createDome(const std::string &imageName,
						  const std::string &lightImagePath);
  ///
  /// \brief createPlane
  /// \param type
  /// \return
  ///
  std::shared_ptr<Plane> createPlane(Plane::type type);
  ///
  /// \brief createImage
  /// \param path
  /// \return
  ///
  ImageHandle createImage(const std::string &path, const scalar gain,
						  const scalar gamma);
  ///
  /// \brief createGeometry
  /// \param path
  /// \param transform
  /// \return
  ///
  vxTriangleMeshHandle createGeometry(const std::string &path,
									  const Matrix44 &transform);
  ///
  /// \brief createCylinder
  /// \return
  ///
  CylinderHandle createCylinder();
  ///
  /// \brief grids
  /// \return
  ///
  const std::vector<GeometryHandle> &geometries() const { return m_geometries; }
  /// Stable identity of a hit for path fingerprints. Geometry indices start
  /// at 1, planes use the high bit, misses are 0xffffffff.
  std::uint32_t hitObjectId(const Collision &col) const;
  std::vector<std::shared_ptr<Grid>> &grids();
  ///
  /// \brief shaders
  /// \return
  ///
  std::vector<vxShaderHandle> shaders() const;
  ///
  /// \brief setShaders
  /// \param shaders
  ///
  void setShaders(const std::vector<vxShaderHandle> &shaders);
  ///
  /// \brief domeThrowRay
  /// \param ray
  /// \param collide
  /// \return
  ///
  int domeThrowRay(const Ray &ray, Collision &collide) const;
  ///
  /// \brief getImage
  /// \param node
  /// \return
  ///
  ImageHandle getImage(const vxNodeHandle &node);

  ///
  /// \brief domeComputeLight
  /// \param ray
  /// \param collide
  /// \return
  ///
  int domeComputeLight(const Ray &ray, Collision &collide) const;
  ///
  /// \brief domeDirectLight
  /// \param ray
  /// \param collide
  /// \return
  /// Sun light from the dome, zero when the sun is behind the surface or a
  /// shadow ray hits something.
  Color domeDirectLight(const Ray &ray, const Collision &collide) const;

  ///
  /// \brief createSphere
  /// \return
  ///
  SphereHandle createSphere();
  ///
  /// \brief buildSpheres
  ///
  void buildSpheres();
  ///
  /// \brief buildFractureClouds
  /// Point-cloud microfractures imported from a mesh.
  ///
  void buildFractureClouds();

  ///
  /// \brief accelName
  /// \return
  /// Name of the acceleration structure backend in use.
  const char *accelName() const { return m_accel->name(); }
  ///
  /// \brief accel
  /// \return
  /// The acceleration structure in use.
  const AccelStructure &accel() const { return *m_accel; }
  ///
  /// \brief switchAccel
  /// \param name
  /// \return
  /// Replaces the acceleration structure with another backend that gets the
  /// same visibles (used by tests that compare backends on one built scene).
  /// Returns false, and changes nothing, when the name is not registered.
  bool switchAccel(const std::string &name);

  ///
  /// \brief throwRay
  /// \param ray
  /// \return
  /// True when the ray hits a visible or a plane.
  bool throwRay(const Ray &ray) const;
  ///
  /// \brief throwRay
  /// \param ray
  /// \param collide
  /// \return
  /// Closest hit among the acceleration structure and the planes. Planes are
  /// tested first so their distance bounds the search. On a tie the earlier
  /// candidate wins. Returns 1 on a hit.
  int throwRay(const Ray &ray, Collision &collide) const;
  // The launch direction is needed for the sampling PDF. Shading and the
  // environment use the arrival tangent returned in the mutable ray.
  int traceIncoming(Ray &ray, Collision &hit) const;
  // Distances and sag are metres. An unbounded miss ends in uniform air.
  GradedRay::State traceAir(const Ray &launch, Collision &hit,
      scalar limit = std::numeric_limits<scalar>::infinity(), scalar sag = 1e-7) const;
  int throwStraight(const Ray &ray, Collision &hit,
      scalar limit = std::numeric_limits<scalar>::infinity()) const;
  ///
  /// \brief hasCollision
  /// \param ray
  /// \return
  /// True when the acceleration structure or a plane is in the ray's way.
  bool hasCollision(const Ray &ray) const;
};

} // namespace vxCore
#endif
