# Compound lenses

The [lens tracer](../../source/TripletLens.cpp) contains three original designs for vxR. They share the existing rear stop, polygonal or curved iris blades and physical sensor gate. Each specialty lens has a built-in prescription. The older four-column `.lens` files contain spherical faces with fixed indices and no glass identifiers.

| Camera `lensModel` | Gate width | Rear stop diameter | Nominal object distance from rear stop | Optical layout |
|---|---:|---:|---:|---|
| `anamorphic` | 24 mm | 3 mm | 800 mm | Four spherical elements and two cemented cylindrical doublets |
| `splitDiopter` | 24 mm | 3 mm | 800 mm | The same four-element taking lens with a partial plano-convex attachment |
| `probe` | 6 mm | 1.4 mm | 233–250 mm | Four cemented relay doublets, a field lens and a four-element macro objective |

Multiply `focusDistance` by `lensMmPerUnit` to get the object distance in millimetres. In a metre-scale scene use 1000. The sensor lies behind the rear stop. Light paths start at the sensor and emerge into the scene at the front glass. Keep the lens barrel clear of scene geometry. The optical model checks the clear aperture of each face and the split edge, while the scene accelerator first tests the ray after it leaves the lens. Housing collisions and the shadow cast by the camera body remain outside the model.

## Design and focus

The designs use geometric spot sizes at several fields and conjugates to choose curvatures and separation. Focus uses a first-order transfer matrix at the helium d-line, 587.5618 nm. It moves the sensor. Individual rays then follow exact surface intersections and vector Snell refraction. Aberrations, field clipping and the change of field with focus are properties of these prescriptions. These are experimental designs with no claim of matching a commercial lens or manufacturing tolerances.

**Anamorphic.** Each cylindrical surface curves along X. The vertical meridian sees plane slabs and sets the sensor distance. The front doublet then moves until the horizontal meridian focuses at the same distance. The solver checks that the two groups stay within travel and that their caps stay separated. Near the centre the 800 mm conjugate spans about 1.37 times as much subject width per millimetre of sensor as height. This rises to about 1.43 at 8 m. The output is the squeezed sensor image. Horizontal expansion by the measured ratio is a display choice. Off-axis distortion and changes with focus preclude a single exact expansion factor.

Use `anamorphicScale` (positive, default 1) to build a geometrically similar anamorphic lens at another format. It scales the vertex positions, radii, clear apertures and front group travel. Set `sensorWidthMM` and `stopDiameterMM` separately for the desired gate and iris. Keep `lensMmPerUnit` consistent with scene geometry. The longer glass paths in a larger lens absorb more light. Check throughput and set a fixed gain for comparisons.

For a directly viewable rectangular-pixel capture, vxR's film height divided by width is `tan(horizontalAperture/2) / tan(verticalAperture/2)`. Set this to the output height divided by width times the desired horizontal expansion. With `pixelFilter = "box"` each pixel integrates that area on film. For example, use a ratio of 0.7875 at 3840 × 2160 for 1.4× expansion. Do not expand that image again. A fixed expansion preserves changes in squeeze with focus. Studio uses first-order X and Y field scales for this lens. Distortion and pupil clipping appear only in the ray trace.

**Split diopter.** The uncovered half defines the far conjugate. The attachment runs from 25 to 27.5 mm and has a 13 mm clear radius. `splitPower` is positive, up to 10 dioptres. At default `splitRotation = 0`, glass covers X below `splitOffsetMM`, whose magnitude must be less than 13 mm. Rotation in degrees turns the dividing line's normal from X toward Y. Rays meeting the blackened cut face are lost. Pupil samples near the seam can reach either focus. For far distance F in millimetres and power P, the covered paraxial distance is approximately

```
27.5 + 1 / (P / 1000 + 1 / (F - 25 - 2.5 / 1.5168))
```

For F = 800 mm and P = 1 D, the near distance is about 464 mm. The filter acts on ray crossings in the pupil and does not partition the image into two post-processed regions.

**Probe.** Two relay stages preserve image parity in a 14.8 mm clear bore. The field lens feeds the objective at the tip. The front vertex is 215.166 mm from the stop. At a focus distance of 233 mm the working distance is about 17.8 mm. At the d-line the 6 mm gate spans about 24 mm on that subject plane. Moving to a 250 mm focus distance increases that span to about 44 mm. The effective focal length is 5.71 mm. The long sensor-to-stop distance makes this a slow lens. At small pupils the geometric spot understates blur from diffraction.

## Glass and radiometry

The numerical glass data come from the SCHOTT Zemax catalog of 2017-01-20b via the CC0 RefractiveIndex.INFO database for [N-BK7](https://raw.githubusercontent.com/polyanskiy/refractiveindex.info-database/main/database/data/specs/schott/optical/N-BK7.yml), [N-SK16](https://raw.githubusercontent.com/polyanskiy/refractiveindex.info-database/main/database/data/specs/schott/optical/N-SK16.yml) and [N-SF6](https://raw.githubusercontent.com/polyanskiy/refractiveindex.info-database/main/database/data/specs/schott/optical/N-SF6.yml). The tracer evaluates the three-term Sellmeier equations in micrometres and interpolates the tabulated extinction coefficient k linearly in wavelength. The final two samples are far apart at 700 and 1060 nm. Deep-red absorption therefore has limited resolution.

The camera uses the path wavelength from 380 to 780 nm. With `spectralTransport = 0` the specialty lenses use d-line refraction and absorption at every face. Air has index 1. Surface transmission uses unpolarized dielectric Fresnel. Bulk attenuation is exp(−Σ 4π k L / λ) with path length L and wavelength λ in the same units. The sampling weight includes projected pupil area, the sensor cosine, inverse pupil density and fixed sensor gain. Blocked paths contribute zero.

With `lensGhosts = 1` each sample chooses direct transmission with probability 0.8 or one of the possible pairs of reflecting faces with total probability 0.2. The path between reflections traverses the prescription in reverse. Every transmission, reflection and extra glass distance contributes to its weight, divided by the path's selection probability. These ideal uncoated surfaces can yield strong ghosts. The model omits higher reflection orders, sensor reflections, optical coatings, cement thickness, scatter, diffraction and wave interference. Anamorphic flare streaks are not synthesized.

The [standalone checks](../../tools/test_specialty_lenses.cpp) measure spots and vignetting against scene coordinates and compare the split lens's axial ghosts against the analytic Fresnel and absorption products. They generate no images.
