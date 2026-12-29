# Optical data used by vxR

The GGX `conductor` setting selects one of the three immutable profiles below. The renderer embeds the tables at build time. Optical constants use the dimensionless complex index `n + i k` relative to air, with positive extinction coefficient `k`. Wavelengths are in nanometres.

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
