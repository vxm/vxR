#pragma once

#include "Vector.h"
#include <string>
#include <vector>

namespace vxCore
{
// Geometric optics traced from film towards subject, with a built-in triplet.
// Local coordinates are millimetres. Sample the rear plane at z = 0.
class TripletLens
{
public:
	struct Settings
	{
		scalar mmPerUnit = 85;
		scalar sensorWidth = 46.22;
		scalar stopDiameter = 3; // circumdiameter
		unsigned blades = 7; // 0 for a circle
		scalar rotation = 0; // degrees
		scalar bladeCurvature = 0; // circumradius / blade arc radius
		scalar exposure = 423.35; // fixed sensor gain, independent of the stop
		std::string lensFile; // empty selects the original triplet
		scalar stopZ = 0; // zero for the rear stop, otherwise in an air gap
		bool fullPupil = false; // uniform reference for an internal iris
		std::string specialty; // anamorphic, splitDiopter or probe
		scalar splitPower = 1; // positive dioptres
		scalar splitOffset = 0; // signed mm from axis
		scalar splitRotation = 0; // degrees about the axis
		bool ghosts = false;
		scalar anamorphicScale = 1; // geometric scale of glass and travel, stop and gate stay explicit
	};
	struct StopSample
	{
		v3s point;
		scalar inversePdf; // area in mm² per unit square of random inputs
	};
	struct Sample
	{
		v3s origin = v3s::zero, direction = v3s::constZ;
		scalar weight = 0;
		bool ghost = false;
	};
	TripletLens(const Settings &settings, scalar focusDistance);
	void refocus(scalar focusDistance);
	StopSample sampleStop(scalar u, scalar v) const;
	Sample trace(scalar filmX, scalar filmY, scalar u, scalar v,
				 scalar nm = 0, scalar ghostSample = .5) const;
	scalar frontVertex() const { return m_surfaces.back().z; }
	scalar sensorDistance() const { return m_distance; }
	scalar effectiveFocalLength() const { return m_efl; }
	scalar sensorWidth() const { return m_settings.sensorWidth; }
	scalar mmPerUnit() const { return m_settings.mmPerUnit; }
	scalar fieldScale() const { return m_fieldScale; }

private:
	struct Surface
	{
		scalar z, curvature, index, clearRadius;
		unsigned glass = 0;
		bool cylinder = false;
		scalar sag(scalar radius) const;
	};
	StopSample samplePupil(scalar filmX, scalar filmY, scalar u, scalar v) const;
	bool insideStop(const v3s &point) const;
	static std::vector<Surface> readSurfaces(const std::string &file);
	void specialtySurfaces();
	Settings m_settings;
	std::vector<Surface> m_surfaces;
	v3s m_cutNormal;
	scalar m_distance = 0, m_efl = 0, m_fieldScale = 0;
	scalar m_area = 0, m_rotation = 0, m_sin2 = 0, m_arcOffset = 0;
	size_t m_irisAfter = 0;
	scalar m_pupilScale = 0, m_pupilShift = 0, m_rearMaxZ = 0, m_cosHalfBlade = 0;
};
}
