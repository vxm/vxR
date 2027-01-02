cmake_minimum_required(VERSION 3.16)

project(vxR LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)

# Translation units from the old qmake project, without the unused Qt windows.
set(VXR_SOURCES
	source/main.cpp
	source/ImageProperties.cpp
	source/TimeUtils.cpp
	source/FileUtils.cpp
	source/MathUtils.cpp
	source/PathRng.cpp
	source/PathTrace.cpp
	source/Ggx.cpp
	source/Subsurface.cpp
	source/MineralOptics.cpp
	source/QuartzPhase.cpp
	source/SandPacking.cpp
	source/SandStain.cpp
	source/SpectralPath.cpp
	source/Conductor.cpp
	source/Mis.cpp
	source/MisUnitTest.cpp
	source/SkyDistribution.cpp
	source/renderPresset.cpp
	source/imageData.cpp
	source/sseUtils.cpp
	source/MathUtilsUnitTest.cpp
	source/TransformUnitTest.cpp
	source/StringUtils.cpp
	source/VectorUtils.cpp
	source/Matrix33.cpp
	source/Matrix44.cpp
	source/Quaternion.cpp
	source/Light.cpp
	source/LightPaths.cpp
	source/Ramp.cpp
	source/BoundingBox.cpp
	source/Box.cpp
	source/BoxCreator.cpp
	source/AccelStructure.cpp
	source/BroadPhase.cpp
	source/Bvh.cpp
	source/MeshBvh.cpp
	source/MeshInstance.cpp
	source/MeshLights.cpp
	source/ThermalLayer.cpp
	source/AccelUnitTest.cpp
	source/ShaderUnitTest.cpp
	source/BucketList.cpp
	source/Camera.cpp
	source/TripletLens.cpp
	source/CirclesMap.cpp
	source/Clock.cpp
	source/Collision.cpp
	source/Color.cpp
	source/ContactBuffer.cpp
	source/Dome.cpp
	source/GeoGrid.cpp
	source/Geometry.cpp
	source/GeometryImporter.cpp
	source/Global.cpp
	source/Grid.cpp
	source/Volume.cpp
	source/GridUnitTest.cpp
	source/Image.cpp
	source/LegoBlock.cpp
	source/Manager.cpp
	source/Map.cpp
	source/Map2d.cpp
	source/Node.cpp
	source/NonSequentalPool.cpp
	source/PerfStats.cpp
	source/Pixel.cpp
	source/Object.cpp
	source/Plane.cpp
	source/PLYImporter.cpp
	source/Point.cpp
	source/Process.cpp
	source/Ray.cpp
	source/RayEmitter.cpp
	source/RenderProcess.cpp
	source/LiveView.cpp
	source/StillCheckpoint.cpp
	source/Sampler.cpp
	source/Scene.cpp
	source/SceneParser.cpp
	source/Shader.cpp
	source/Vector.cpp
	source/Value.cpp
	source/UnitTest.cpp
	source/TriRef.cpp
	source/TriangleMesh.cpp
	source/HeightField.cpp
	source/HeatedAir.cpp
	source/AirPath.cpp
	source/ArcBounds.cpp
	source/Stopwatch.cpp
	source/Status.cpp
	source/StandardShader.cpp
	source/Cylinder.cpp
	source/Denoise.cpp
	source/Temporal.cpp
	source/visible.cpp
	source/LightShader.cpp
	source/Sphere.cpp
	source/FractureCloud.cpp
	source/FractureImporter.cpp
	source/ConvexGeometry.cpp
	source/stb_image_impl.cpp
	source/tinyexr_impl.cpp
)

add_executable(vxR ${VXR_SOURCES})

find_path(OIDN_INCLUDE_DIR OpenImageDenoise/oidn.h
	HINTS /opt/homebrew/include /usr/local/include)
find_library(OIDN_LIBRARY OpenImageDenoise
	HINTS /opt/homebrew/lib /usr/local/lib)
if(NOT OIDN_INCLUDE_DIR OR NOT OIDN_LIBRARY)
	message(FATAL_ERROR
		"Open Image Denoise was not found. Install it with: brew install open-image-denoise")
endif()

target_include_directories(vxR PRIVATE
	${CMAKE_SOURCE_DIR}/headers
	${CMAKE_SOURCE_DIR}/source
	${CMAKE_SOURCE_DIR}/third_party/stb
	${CMAKE_SOURCE_DIR}/third_party/tinyexr
	${OIDN_INCLUDE_DIR}
)

target_link_libraries(vxR PRIVATE Threads::Threads z ${OIDN_LIBRARY})

# Counters and phase timers behind --stats. OFF compiles every call site away.
option(VXR_PERF_STATS "Compile the PerfStats counters" ON)

target_compile_definitions(vxR PRIVATE
	$<$<CONFIG:Debug>:_DEBUG>
	VXR_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
	VXR_BUILD_TYPE="$<CONFIG>"
)
if(NOT VXR_PERF_STATS)
	target_compile_definitions(vxR PRIVATE VXR_NO_PERF_STATS)
endif()

# x86 SIMD flags from the old qmake release config. Apple Silicon rejects them.
set(VXR_ARCH_FLAGS)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|i686)$")
	list(APPEND VXR_ARCH_FLAGS -msse2 -mssse3 -mfpmath=sse)
endif()

# Keep the same binary64 semantics across the renderer and its tests, including
# optimized builds. Reassociation would erase the compensation in radiance sums.
if(MSVC)
	target_compile_options(vxR PRIVATE /fp:strict)
else()
	set(VXR_RELEASE_FLAGS -fomit-frame-pointer -march=native -mtune=native ${VXR_ARCH_FLAGS})
	target_compile_options(vxR PRIVATE
		"$<$<CONFIG:Release>:${VXR_RELEASE_FLAGS}>"
		"$<$<CONFIG:RelWithDebInfo>:${VXR_RELEASE_FLAGS}>"
		-fno-fast-math -ffp-contract=off
	)
	if(APPLE)
		# Darwin's combined sincos can round differently from the individual
		# libm functions. Keep sampling angles consistent across build modes.
		target_compile_options(vxR PRIVATE -fno-builtin-sin -fno-builtin-cos)
	endif()
	target_link_options(vxR PRIVATE -fno-fast-math)
endif()

include(CheckIPOSupported)
check_ipo_supported(RESULT vxr_ipo_supported OUTPUT vxr_ipo_error)
if(vxr_ipo_supported)
	set_property(TARGET vxR PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
endif()

# Compares two images for the A/B benchmarks, see tools/ab_bench.py.
add_executable(vxr_imgdiff tools/vxr_imgdiff.cpp)
target_include_directories(vxr_imgdiff PRIVATE ${CMAKE_SOURCE_DIR}/third_party/stb)

# Opt-in transport tests. No application entry point, image tests or renders.
set(QUARTZ_TEST_SOURCES ${VXR_SOURCES})
list(FILTER QUARTZ_TEST_SOURCES EXCLUDE REGEX "(main|UnitTest)\\.cpp$")
add_library(vxr_optics_core OBJECT EXCLUDE_FROM_ALL ${QUARTZ_TEST_SOURCES})
add_executable(vxr_quartz_test EXCLUDE_FROM_ALL tools/test_quartz.cpp $<TARGET_OBJECTS:vxr_optics_core>)
add_executable(vxr_specialty_test EXCLUDE_FROM_ALL tools/test_specialty_lenses.cpp $<TARGET_OBJECTS:vxr_optics_core>)
add_executable(vxr_heat_test EXCLUDE_FROM_ALL tools/test_heated_air.cpp $<TARGET_OBJECTS:vxr_optics_core>)
# Link the two instrumented translation units first. The archive supplies
# the remaining engine objects. Production renders have no replay hooks.
add_library(vxr_replay_core STATIC EXCLUDE_FROM_ALL $<TARGET_OBJECTS:vxr_optics_core>)
add_executable(vxr_replay EXCLUDE_FROM_ALL tools/replay_scree.cpp source/RenderProcess.cpp source/Subsurface.cpp)
foreach(target vxr_optics_core vxr_quartz_test vxr_specialty_test vxr_heat_test vxr_replay)
    foreach(prop INCLUDE_DIRECTORIES COMPILE_DEFINITIONS COMPILE_OPTIONS LINK_OPTIONS LINK_LIBRARIES)
        set_property(TARGET ${target} PROPERTY ${prop} "$<TARGET_PROPERTY:vxR,${prop}>")
    endforeach()
endforeach()
target_compile_definitions(vxr_replay PRIVATE VXR_REPLAY)
set_property(TARGET vxr_replay PROPERTY LINK_LIBRARIES vxr_replay_core "$<TARGET_PROPERTY:vxR,LINK_LIBRARIES>")
