# Optical data used by vxR

The GGX `conductor` setting selects one of the three immutable profiles below. The renderer embeds the tables at build time. Optical constants use the dimensionless complex index `n + i k` relative to air, with positive extinction coefficient `k`. Wavelengths are in nanometres.

## Quartz and sand

The original RGB profiles and their calibrations follow. With `spectralTransport = 1`, [wavelength-dependent transport](quartz-transport.md) uses the same inputs and a new fit at the dispersive 550 nm index.

The two [mineral profiles](../../source/MineralOptics.cpp) use different experiments. Each rate is per metre of travel in solid mineral. Air pores have no mineral extinction. These are RGB approximations with distinct uncertainties.

### Vein quartz

The [Herbin et al. (2023) S1 table](https://eodg.atm.ox.ac.uk/ARIA/data_files/Minerals/Quartz/Quartz_%28Herbin_et_al_2023%29/quartz_Herbin_2023.ri) reports optical constants retrieved from randomly oriented airborne crystalline quartz particles smaller than 63 µm. [The paper](https://doi.org/10.1080/02786826.2023.2165899) describes the inversion. We use three rows as a proxy for the host mineral. Applying these constants to centimetre-scale material has substantial uncertainty, particularly the small imaginary part of the index. The scene uses a single refractive index of 1.542. No birefringence or wavelength-dependent paths are implied.

| Channel | Wavenumber (cm⁻¹) | Vacuum wavelength (nm) | k | Absorption (m⁻¹) | Modelled scattering (m⁻¹) | Mean scattering cosine |
|---|---:|---:|---:|---:|---:|---:|
| R | 16100 | 621.12 | 6.28332 × 10⁻⁶ | 127.12 | 6281 | 0.9502 |
| G | 18200 | 549.45 | 5.54056 × 10⁻⁶ | 126.72 | 6742 | 0.9540 |
| B | 21700 | 460.83 | 4.62559 × 10⁻⁶ | 126.14 | 5656 | 0.9458 |

Absorption follows `σa = 4π k × 100 × wavenumber`. We exclude the scattering of the aerosol particles in air. The [inclusion model](../../source/QuartzPhase.cpp) uses a different specimen. [Kinnunen (1989), table 2, specimen 3](https://www.geologinenseura.fi/sites/geologinenseura.fi/files/sgs_bt_061_2_pages_197_208.pdf#page=5) measured a 0.917% fluid inclusion fraction and a mean inclusion intercept of 3.13 µm in vein quartz from Palokiimaselkä. The model replaces the varied inclusions with equal spheres of radius ¾ of that intercept. It approximates their contents with [distilled water at 20 °C](https://doi.org/10.1364/AO.46.003811). This omits brine concentration, vapour bubbles, size dispersion, clustering and cracks.

For independent spheres, the number of geometric interceptions per metre is the volume fraction divided by the mean intercept. Multiplying by the Lorenz–Mie scattering efficiency gives `σs`. We integrate the unpolarized angular response over 16,384 bins per band and sample the resulting distributions directly. Only the denoising guide uses the reduced rate `σs (1 − g)`. At each flight, the current RGB weights determine the channel proposal. Both the distance and direction estimators divide by the corresponding mixture probability. Absorption acts along the entire travelled segment, including any clipped leg up to a boundary.

### Quartz sand

[Shepard and Helfenstein (2007), tables 1 and 2](https://agupubs.onlinelibrary.wiley.com/doi/full/10.1029/2005JE002625) report a 310 ± 80 µm quartz sand sample with about 50% porosity. Their 550 nm baseline photometric inversion gives a whole-grain albedo of 0.95 and two-term Henyey–Greenstein parameters b = 0.21 and c = −0.55. The mean cosine in the direction of travel is −bc = 0.1155. The authors discuss non-uniqueness of the fitted parameters.

The [numerical fit](../../tools/quartz_sand_fit.h) samples the projected disc of an isolated 310 µm sphere in air, including Fresnel reflection, refraction, repeated internal reflections, isotropic internal scattering and absorption. It matches those two whole-grain moments by varying the two internal rates. This yields approximately **107.55 m⁻¹ absorption** and **7,260 m⁻¹ scattering**. The extra digits in code reproduce the fit. These effective rates depend on the assumed shape and internal phase function. They are inferred from photometry of packed grains and are not unique measurements of the crystal interior.

We apply the 550 nm result equally to RGB. The model does not infer a yellow absorption spectrum from one wavelength. All resolved bed grains use this profile. The surface shader's `sandQuartzFraction` still influences surface detail. The nominal diameter and spacing match the sample mean and approximate its porosity, while the packing clips overlapping grains and omits the measured size distribution.

An independent bulk benchmark has different conditions. [Kühl and Jørgensen (1994), table 2](https://www.mbl.ku.dk/MKuhl/pages/PDF/Kuhl%26Jorgensen1994.pdf) report an asymptotic attenuation of 2.33 mm⁻¹ and derived absorption of 0.86 ± 0.10 mm⁻¹ for a **bed** of dry 125–250 µm grains at 650 nm. These values include the effects of the granular medium. A future comparison should reproduce their experiment before comparing bulk observables. Neither number is an input to the solid-grain walk.

### Iron-stained sand

The optional `sandStain = "limonite"` combines three independent observations. No single specimen supplied the spectrum, grain counts and bed reflectance.

* **Mineral absorption.** [Waterloo NPSG](https://www.npsg.uwaterloo.ca/data/sand.php) describes limonite as hydrous ferric oxides dominated by goethite. [limonite.inc](limonite.inc) retains the 12 points bracketing the visible range in [B. Kimmel's tabulation](https://www.npsg.uwaterloo.ca/data/sand/limonite/limonite_k.m) of Egan and Hilgeman (1979), table V-16, p. 107. These values describe the pigment. No direct absorption spectrum of an entire stained grain is assumed.
* **Occurrence.** [Sullivan and Koppi (1998), table 1](https://www.academia.edu/111941372/Iron_staining_of_quartz_beach_sand_in_southeastern_Australia) report 40.4% stained quartz and 55.8% unstained quartz in Valla Beach sand (2.5Y 7/4). Within the quartz population that gives 40.4 / 96.2 ≈ 42%. The stains in their samples were iron-rich clay, often patchy or in crevices, with goethite the main iron oxide.
* **Colour constraint.** [Bullard and White (2002), §§6–8 and 14](https://agupubs.onlinelibrary.wiley.com/doi/full/10.1029/2001JB000454) give a field spectral redness range of 0.404–0.446 for six pale Simpson–Strzelecki dune sands (10YR 7/4–8/4). We fit to its pale endpoint, 0.404. The metric is red reflectance divided by the sum of the three band reflectances. We follow §6 for the bands, 600–700 nm red, 500–600 nm green and 400–500 nm blue. The wavelength labels for red and blue are reversed in §8.

**Geometry and transport.** Each seeded lattice site has a repeatable chance of carrying a uniform absorbing shell. We borrow the thickness-to-diameter ratio of 5 µm per 1.2 mm from [Kimmel and Baranoski (2007), table 2](https://www.npsg.uwaterloo.ca/resources/docs/opex2007.pdf#page=9). This assumption gives a 1.29 µm shell at 310 µm diameter. The [walk](../../source/Subsurface.cpp) counts only the part outside the spherical core, clipped at contacts, collisions, chips and the sand surface. The QS550 substrate still acts throughout the grain. The stain adds absorption only. We leave scattering, refraction and reflection at mineral boundaries unchanged.

The [filter](../../source/SandStain.cpp) interpolates log₁₀(k) linearly in wavelength. At wavelength λ in metres, the absorption coefficient is 4πk/λ in m⁻¹. Beer–Lambert transmission is exp(−4πkL/λ), where L sums each shell distance in metres times its fitted loading. Summing first avoids repeated conversion to RGB. Each exterior estimate integrates transmission against D65 and the CIE 1931 observer at 1 nm intervals from 380 to 780 nm, converts to linear sRGB and divides by the corresponding unfiltered white per channel. Out-of-gamut results are bounded to [0,1]. An equivalent 1 µm pigment path transmits (0.98228, 0.82947, 0.45222). This daylight approximation shares RGB ray directions. It cannot predict spectral changes under arbitrary illumination.

**Calibration.** The [numerical probe](../../tools/sand_stain_fit.h) uses a flat packed bed and the Fallen Quartz grain settings. It approximates the paper's laboratory geometry by reciprocity, launching along the normal and averaging a 40–50° outgoing annulus around the 45° direction. It includes surface reflection and transmitted paths, divides by a unit Lambertian reference and approximates the instrument bands with rectangular 1 nm midpoint sums. Field illumination and the actual radiometer response differ.

| Probe | Launches | Red | Green | Blue | Red fraction |
|---|---:|---:|---:|---:|---:|
| Fit | 80,000 | 0.4132 | 0.3535 | 0.2561 | 0.4040 |
| Independent seed | 20,000 | 0.4172 | 0.3539 | 0.2552 | 0.4065 |

The first crossing gives an effective loading of about 0.306. Extra digits in the code reproduce the numerical fit. The loading absorbs uncertainty in shell geometry, mineral mixtures and the neutral substrate. It cannot be read as a measured mass or volume fraction. The second run checks sampling repeatability. Matching one ratio leaves the absolute reflectance, angular dependence and detailed spectrum of a particular dune unverified.

## Copper and gold

[Johnson and Christy, *Optical Constants of the Noble Metals* (1972)](https://doi.org/10.1103/PhysRevB.6.4370) measured these metals at room temperature. The [copper](https://raw.githubusercontent.com/polyanskiy/refractiveindex.info-database/main/database/data/main/Cu/nk/Johnson.yml) and [gold](https://raw.githubusercontent.com/polyanskiy/refractiveindex.info-database/main/database/data/main/Au/nk/Johnson.yml) tabulations come from the RefractiveIndex.INFO database under [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/).

[copper.inc](copper.inc) and [gold.inc](gold.inc) each retain the 16 original rows from 0.3679 to 0.8211 µm, including one point beyond each integration limit. The only unit change is multiplication of wavelength by 1000. The sample spacing is nonuniform.

## Copper mineral deposits

The optional `patinaSpectrum = "usgs"` setting uses two laboratory reflectance spectra from Clark, R.N., Swayze, G.A., Wise, R.A., Livo, E., Hoefen, T.M., Kokaly, R.F., and Sutley, S.J. (2003), [USGS Digital Spectral Library splib05a, Open-File Report 03-395](https://doi.org/10.3133/ofr03395). The USGS Beckman measurements are directional-conical absolute reflectance (AREF). These are mineral-rich specimens with other constituents. Neither is a measurement on the Venus or a pure synthetic film.

| Mineral and sample description | Original data | Linear RGB under D65 |
| --- | --- | --- |
| [Cuprite HS127](https://pubs.usgs.gov/of/2003/ofr-03-395/DESCRIPT/M/cuprite_hs127.html) | [HS127.3B, record 2296](https://pubs.usgs.gov/of/2003/ofr-03-395/ASCII/M/cuprite_hs127.2296.asc) | (0.04149718, 0.03779020, 0.03657224) |
| [Malachite HS254](https://pubs.usgs.gov/of/2003/ofr-03-395/DESCRIPT/M/malachite_hs254.html) | [HS254.3B, record 4267](https://pubs.usgs.gov/of/2003/ofr-03-395/ASCII/M/malachite_hs254.4267.asc) | (0.15088160, 0.25292135, 0.18686230) |

[patina.inc](patina.inc) joins the two files on wavelength. Skip the first 16 lines of each file, retain 0.378600 through 0.781000 µm inclusive and multiply wavelengths by 1000. The 189 rows retain the two reflectance fractions unchanged and omit the standard deviations. All retained rows contain measurements. The renderer interpolates each curve to the 1 nm observer grid, integrates it under D65 and divides each linear RGB channel by the perfect reflector for the same illuminant. This uses the same compensated sums and white normalization as the bare conductors.

The shader treats each sample as a diffuse proxy for the entire return from its share of the surface. This assumes Lambertian scattering because the measurements do not specify the angular distribution. The existing procedural weathering field sets the relative areas of the two deposits. The remaining copper and original dielectric retain their GGX responses. These data provide neither complex refractive indices nor a time or thickness calibration. Transport remains RGB.

## Tin bronze

[bronze.inc](bronze.inc) is an **approximate digitization** of the measured Cu90 Sn10 markers in figures 2 and 3 of [Robin et al., *Virtual Replication of the Idalion Tablet*, VAST 2010, p. 20](https://diglib.eg.org/server/api/core/bitstreams/d3fec3d4-c1de-48e4-8f26-3c645f47003e/content#page=4). The alloy contains 90% copper and 10% tin. The same figures also show a separate **computed** curve for the tablet's 2.4% tin alloy. That curve is excluded.

- The source is a pair of plots. The 81 samples at 5 nm intervals from 380 through 780 nm estimate the centers of the blue crosses. Only the numerical estimates are included here. The Eurographics Association retains copyright in the paper and figures.
- For reproducibility, on the 619 × 434 embedded plots the wavelength endpoints lie at x ≈ 73.2 and 600.45 for figure 3, and 65.9 and 600.55 for figure 2. With y measured downward, the respective axes span 394.92 to 47.78 for n from 0 to 2.5 and 394.98 to 47.80 for κ from 0 to 30. Read the blue marker centroid within about 2.65 pixels of each sample column, excluding other series. One vertical pixel corresponds to roughly 0.0072 in n or 0.086 in κ. Overlap and image compression can introduce further error.
- Following [Callet's optical convention, equation 3](https://www.colour.org.uk/wp-content/uploads/2020/02/CalletSpectralSimulation-final-min.pdf#page=4), the plotted index is `n (1 + i κ)`. The digitization rounds n to three decimals and κ to two, then stores `k = n κ`. The product's extra digits carry the conversion through interpolation. They do not imply additional measurement precision.

This profile describes bare alloy. Other tin concentrations, different finishes and surface oxides can have substantially different optical properties.

## Observer and illuminant

[daylight.inc](daylight.inc) adapts two 2019 datasets from the International Commission on Illumination (CIE), Vienna. Both sources and the combined table are licensed under [Creative Commons Attribution-ShareAlike 4.0 International](https://creativecommons.org/licenses/by-sa/4.0/). The adaptation joins rows by wavelength, crops the interval to 380–780 nm inclusive and reformats the 401 rows as C++ initializers. The retained numeric values are unchanged.

| CIE dataset | DOI | MD5 of original CSV |
| --- | --- | --- |
| [CIE 1931 colour-matching functions, 2° observer](https://cie.co.at/datatable/cie-1931-colour-matching-functions-2-degree-observer) | [10.25039/CIE.DS.xvudnb9b](https://doi.org/10.25039/CIE.DS.xvudnb9b) | `17cca777db64b17170f06f67ce9d3ab7` |
| [CIE standard illuminant D65](https://cie.co.at/datatable/cie-standard-illuminant-d65) | [10.25039/CIE.DS.hjfjmt59](https://doi.org/10.25039/CIE.DS.hjfjmt59) | `03d4eb9b837c60671627c946fb534deb` |

## From a spectrum to a GGX reflection

[Conductor.cpp](../../source/Conductor.cpp) checks table order, coverage and finite values at compile time. It linearly interpolates n and k separately at 1 nm intervals, without extrapolation. For each band and each microfacet incidence cosine `c = V·H`, it evaluates the [unpolarized conductor Fresnel equations](https://pbr-book.org/4ed/Reflection_Models/Specular_Reflection_and_Transmission) in complex binary64 arithmetic. With `η = n + i k` and `q = sqrt(η² − (1 − c²))`, the power reflectance is

```
Rs = |(c − q) / (c + q)|²
Rp = |(η² c − q) / (η² c + q)|²
F  = (Rs + Rp) / 2
```

The integrator applies D65 and the observer functions, then accumulates XYZ with a compensated trapezoidal sum. It [transforms XYZ to linear sRGB](https://www.w3.org/TR/css-color-4/#color-conversion-code) and divides each channel by the response of a perfect reflector over the same wavelength range. The bounded coefficients below are the values an RGB path uses at normal incidence.

| Profile | Linear R | Linear G | Linear B |
| --- | ---: | ---: | ---: |
| Copper | 0.931734 | 0.622648 | 0.522330 |
| Cu90Sn10 | 0.946834 | 0.653406 | 0.485937 |
| Gold | 1.000000 | 0.728343 | 0.364584 |

The unconstrained red response of gold is about 1.037588. The renderer bounds **material reflectance** to [0, 1] after integration to prevent gain along repeated RGB bounces. Incident illumination and accumulated radiance keep their HDR range. This projection assumes D65 for material conversion. The panorama and path throughput remain RGB, so illumination spectra and wavelength-dependent interactions across bounces are approximations.

The renderer builds a read-only cache per profile by fitting the unbounded integral on 16 intervals of incidence cosine with degree-12 Chebyshev polynomials. It evaluates the polynomial before applying the bounds, preserving smooth changes near gamut crossings. [Shader tests](../../source/ShaderUnitTest.cpp) check the direct integrals at three angles against separately computed references, then compare the cache to direct integration at 1,025 cosines per metal. The absolute channel tolerance of 10⁻¹⁴ measures numerical agreement only. Sampling the data every nanometre does not increase the resolution of the original measurements.
