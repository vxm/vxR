# Heated air above the Sun Court sand

The [heat scene](../scenes/brutalist/heat.vx) places a thin layer of hot, less dense air above the dunes. The index increases towards the cooler air above. This bends nearly horizontal rays upward. Steep rays cross the layer quickly and see little deflection.

## Scene settings

One world unit is one metre. The scene uses dome illumination alone. An active, nonuniform layer currently excludes finite lights, mesh emitters and `vxVolume`.

```text
node
{
name = "heatedSandAir"
type = "vxHeatedAir"
active = "true"
    terrain = "sand drifts"
    ambientC = 28
    surfaceC = 55
    pressurePa = 101325
    scaleHeight = 0.01
    edgeFade = 1
}
```

The required `terrain` string lists active `vxHeightField` names separated by spaces. The first supplies the footprint and spacing. Each additional field contributes its elevation where it overlaps the first. All must be regular grids with increasing world X and Z coordinates. The five numbers above are the defaults.

| Parameter | Meaning |
| --- | --- |
| `ambientC` | Air temperature away from the sand, at least −40 °C |
| `surfaceC` | Air temperature at the thermal surface, between `ambientC` and 100 °C. Equal temperatures restore straight rays. |
| `pressurePa` | Fixed dry-air pressure, 80,000 to 120,000 Pa |
| `scaleHeight` | Positive vertical distance in metres over which the temperature excess falls to 1/e of its starting value |
| `edgeFade` | Positive width of the smooth return to ambient at each outer edge, up to half the shorter side in metres |

## From displaced terrain to temperature

[HeatedAir.cpp](../source/HeatedAir.cpp) reads transformed vertices already built for the sand. At each `wind.vxh` knot it keeps the higher of that surface and `fallen-bank.vxh`, using the same diagonal rule as the triangle mesh for intermediate samples. A tensor product cubic B-spline smooths the resulting heights and supplies continuous analytic slopes. The ray still intersects the original triangles.

In Sun Court the knot spacing is 31.25 mm. Across all 1,538,561 knots, the mesh height relative to the spline ranges from −4.419 to +5.234 mm. Individual pebbles and patches on the statue do not alter this thermal surface.

Write `h = y − ground(x,z)`, `H = scaleHeight` and `u = h/H`. In the interior above the sand the temperature is

```text
t = ambientC + (surfaceC − ambientC) exp(−u)
∇h = (−∂ground/∂x, 1, −∂ground/∂z)
```

This prescribed profile follows [equation 6 in the study of inferior mirages](https://doi.org/10.31349/RevMexFis.68.041301). Its example uses a 3.3 mm decay height. The 10 mm height, 55 °C surface and 28 °C ambient in Sun Court are experimental assumptions. They remain fixed even in shade. The model omits heat exchange, convection, turbulence, humidity and pressure variation with elevation.

Quintic ramps taper the excess to zero at the sides and between eight and ten scale heights. Numerical integration can sample just below the smoothed surface before finding a triangle. For negative `u` the exponential uses `−u / sqrt(1 + 100 u²)` in its exponent to bound the temperature, with another ramp to ambient from `u = −1` to `−2`. This continuation supports intersection finding. Transport inside minerals has its own model. Outside the layer the index is exactly ambient and its gradient is zero.

## From temperature to refractive index

The field uses the dry component of [Ciddor's phase-index equations](https://doi.org/10.1364/AO.35.001566), with 450 ppm CO₂, zero water vapour and vacuum wavelength in integer nanometres from 380 through 780. An RGB path uses 550 nm. The constants and compressibility correction follow [Appendix A](https://seos-project.eu/earthspectra/documents/ciddor-air-refractive-index.pdf#page=6). With Celsius temperature `t`, kelvin temperature `T` and pressure `p` in pascals, the dry density ratio cancels the gas constant and molar mass.

```text
σ = 1000 / wavelength_nm
R = 10⁻⁸ [5792105/(238.0185 − σ²) + 167917/(57.362 − σ²)]
D(t,p) = T Z = T − p (a₀ + a₁ t + a₂ t²) + d p²/T
n = 1 + R (p/101325) D(15,101325) / D(t,p)
∇n = −(n − 1) (∂D/∂t) ∇t / D
```

All quantities use binary64. The gradient includes both terrain slopes and every taper. The maximum first differences of the terrain bound its spline derivatives. Together with the maximum ramp derivative of 15/8 these give a conservative upper bound on ray curvature, `|∇n|/n`, for limiting integration steps.

## Numerical checks and expected scale

The dry-air implementation reproduces all five 633 nm predictions in [Ciddor's Table 1, equation 5 column](https://seos-project.eu/earthspectra/documents/ciddor-air-refractive-index.pdf#page=4) to the printed precision. For example, at 20 °C and 100 kPa it gives `10⁸(n − 1) = 26824.4333`, printed as 26824.4. In a separate check of 100,000 points across the Sun Court field, centred differences with a 0.5 µm offset agreed with the analytic index gradient to within 4.4 × 10⁻¹⁰ m⁻¹ per component.

At 550 nm the Sun Court parameters give `n = 1.00026581073` in ambient air and `1.00024389332` at the thermal surface, with `∂n/∂y = +0.00201042 m⁻¹` there away from the side ramps. In an ideal flat, laterally infinite version of this layer, conservation of `n cos(angle above horizontal)` gives a limiting grazing angle of about 0.38° for a descending ray to turn above the sand. Terrain relief, finite travel distance and occlusion can hide that effect in the actual scene. These are optical checks only.

## Paths and visibility

[GradedRay.h](../headers/GradedRay.h) integrates the geometric-optics ray equation using an [embedded Dormand–Prince 5(4) pair](https://doi.org/10.1016/0771-050X(80)90013-3). Local error targets are 10⁻¹⁰ m for position and optical length and 10⁻¹¹ for tangent error. Geometric and optical lengths have independent compensated sums. For an unbounded miss the lengths end at the last finite point in ambient air. The terminal direction is the quantity needed at infinity.

[AirPath.cpp](../source/AirPath.cpp) clips straight entry to the field, then uses a terrain slope bound to skip regions guaranteed to be ambient. The trajectory can turn upward without a discrete bounce. Over a step of arc length `s`, the distance from the exact curve to its chord is bounded by `max(|∇n|/n) s²/8`. Each [acceleration query](../source/ArcBounds.cpp) expands the endpoint box by this allowance plus numerical padding. A possible crossing triggers subdivision in path order, even when the original chord misses. The final chord uses the normal nearest-hit solver below 10⁻¹⁰ m estimated sag. A partial integration recovers the tangent at the hit. These tolerances do not guarantee an exact answer for a mathematical tangency.

All proposals for dome illumination are densities in the solid angle **at launch**. The BSDF and MIS denominator use that direction. Visibility, surface incidence and the final sky or solar disk lookup follow the bent path. This integrates [reduced radiance L/n²](https://home.cis.rit.edu/~cnspci/references/nicodemus1963.pdf#page=6), normalized to ambient air. In this lossless model a uniform environment stays uniform. The changing direction already accounts for how much of the local hemisphere sees a bright patch. There is no extra gain for focusing. Surface IORs retain the renderer's convention relative to surrounding air. The model omits the small change in relative Fresnel coefficients with air temperature.

Keep MIS enabled. The existing sun proposal is centred on the far-field disk and can become inefficient for a strongly displaced sun. Local lights, emissive meshes and volumes are rejected for a nonuniform field. Supporting them will need finite endpoint connections with a solid-angle Jacobian or integration of extinction and scattering along the arc. The camera and texture filters still approximate differentials using straight rays.

## First 4K comparison

The [two elevated views](../scenes/brutalist/compare.html#heat) use a single HDR dome, the same camera, ten bounces, seed 271828 and two path samples per pixel in RGB. The air uses 550 nm. The control and warm scenes set the sand boundary to 28 °C and 55 °C respectively. The [comparison script](../tools/compare_sun_court.py) checks scene fingerprints, matching settings, sample counts and finite RGB64 values.

| Region | Uniform air mean Y | Heated air mean Y | Mean absolute change in Y | PNG pixels within one level in every channel |
|---|---:|---:|---:|---:|
| Full frame | 0.052160 | 0.052171 | 0.001646 | 98.787% |
| Stairs | 0.027584 | 0.027585 | 0.000040 | 99.998% |
| Dune and shadow | 0.072187 | 0.072196 | 0.002912 | 98.374% |

Y is computed on raw linear samples. The 8-bit PNGs include denoising and the display transform. The dune shows larger differences than the stairs. No clear mirage is visible. At this sample count a deflected ray can change which later surfaces are sampled, so a large pixel difference alone says little about optical displacement. Ray tracing took 176.8 and 980.6 seconds respectively on two workers, excluding image processing. These were development builds with the same compiler settings. Traversal optimizations and concurrent work changed between runs, so these timings give only an indication of cost.

## Grazing view across the dune

Run the [crest test](../README.md#sun-court-with-broken-concrete) with the generated spectral scene. The camera looks across a dune with Venus in focus. This test launches 48 deterministic pupil samples from the sensor center at 550 nm. Of those, 33 pass the Garden 44i lens and reach the sculpture in both the uniform and heated cases. The final directions change by 0.248–0.296 mrad. Corresponding rays land 1.588–1.894 mm apart on the bronze. The distance is measured in three dimensions on the scene mesh. It does not directly predict a displacement in pixels or how visible the effect will be through a finite aperture.

To express one local change in pixels, the test also fixes the sample at the center of the rear pupil plane. It traces the center of the sensor in uniform air, then searches for the sensor coordinates that hit the same point on Venus through warm air. With the 51 mm gate and 3,840 columns the shift is **0.694 pixel**. The solver verifies the final 3D hit to within 10 nm. This is one point at one wavelength and pupil location. Neither the blur across the aperture nor a change in illumination is included. The elevated camera's central ray misses the warm layer entirely.

## Sun Court lens check

A ray leaving the sensor samples the light arriving along the reverse optical path. [The lens](../source/TripletLens.cpp) converts the sampled pupil area to projected solid angle, including the sensor cosine. For a rear plane parallel to the sensor the geometric factor is `cos⁴(θ)/distance²`. The weight also includes inverse sampling density, fixed sensor gain and Fresnel transmission. A blocked trial contributes zero. [The accumulator](../source/RenderProcess.cpp) averages over all trials.

[The flat-field test](../tools/air_lens_test.h) traces the Garden 44i prescription under unit radiance using the 51 mm gate, 3 mm stop and Sun Court focus. Each estimate uses 16 shifted lattices of 28,657 pupil trials. The glass indices in this particular prescription are fixed.

| Sensor position | Guided mean | Full pupil mean | Guided trials passing | Full pupil trials passing | Relative illumination |
|---|---:|---:|---:|---:|---:|
| Center | 0.801842 | 0.802100 | 70.31% | 6.39% | 100% |
| Horizontal edge | 0.443528 | 0.443268 | 64.52% | 4.74% | 55.31% |
| Corner | 0.369648 | 0.369654 | 62.18% | 4.40% | 46.10% |

Guiding finds the pupil much more often. The irradiance estimates agree within 0.06% at these points. The corner loses about 1.12 stops even with uniform incoming radiance. This checks the implementation against a different sampling strategy for the same model. A calibrated photograph would be needed to validate a particular manufactured lens.
