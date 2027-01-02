#pragma once

#include <array>
#include <cmath>

// The renderer and Studio's paraxial preview use one prescription.
// Vertex positions, signed radii and clear radii are in mm at scale 1.
namespace vxCore::optics
{
// SCHOTT glass catalogue, wavelengths in micrometres. See data/lenses/README.md.
enum Glass { Air, BK7, SK16, SF6 };
inline constexpr double dLine = 587.5618;
inline std::array<double,4> indices(double nm)
{
	const auto x = nm*nm*1e-6;
	return {1,
		std::sqrt(1 + 1.03961212*x/(x-.00600069867) + .231792344*x/(x-.0200179144) + 1.01046945*x/(x-103.560653)),
		std::sqrt(1 + 1.34317774*x/(x-.00704687339) + .241144399*x/(x-.0229005) + .994317969*x/(x-92.7508526)),
		std::sqrt(1 + 1.77931763*x/(x-.0133714182) + .338149866*x/(x-.0617533621) + 2.08734474*x/(x-174.01759))};
}

template<class Add>
void takingLens(Add add)
{
	// Taking lens shared by the two attachments. Original dispersive
	// four-element design, optimized for a 24 mm gate and 3 mm rear stop.
	add(0, 19.818177854349, SF6, 4, false);
	add(3.25146421759, -105.450729019038, Air, 4, false);
	add(3.93466515429, -14.587959606209, SF6, 5, false);
	add(4.71752519358, 30.972630153791, Air, 5, false);
	add(5.95003259092, -20.270860819659, SK16, 7, false);
	add(10.45954582224, -10.495394603207, Air, 7, false);
	add(11.10948716717, 32.943539893680, BK7, 8, false);
	add(22.90323483335, 97.580678532439, Air, 8, false);
}

template<class Add>
void cylindricalGroups(Add add)
{
	// Cylindrical cemented doublets, axes parallel to sensor Y.
	add(27.27797096428, 37.390039758792, SK16, 11, true);
	add(30.75015977467, -84.231137010792, SF6, 11, true);
	add(41.00413101372, 11803.456272875876, Air, 11, true);
	add(49.79796110345, -97.506775157048, SF6, 16, true);
	add(52.12573314233, -40.442599223924, SK16, 16, true);
	add(52.92568303567, 36.921520560722, Air, 16, true);
}
}
