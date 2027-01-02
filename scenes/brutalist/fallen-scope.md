# Fallen Venus through the anamorphic lens

[Generate three camera studies](../../tools/fallen_anamorphic.py) from an existing Fallen Venus bank scene. The generator reads the supplied RGB file and writes to a separate folder. It copies the local slab meshes, sediment and stain map, and rebases the shared meshes and sky. A changed input needs a fresh output folder.

~~~sh
python3 -B tools/fallen_anamorphic.py \
    --source images/brutalist/heat/scree-drift-bank-rgb.vx \
    --out images/brutalist/fallen-scope/precision
~~~

The original `scree-bank-rgb.vx` also works. Use [the drift generator](../../tools/brutalist_drift.py) in a separate working directory if the newer bank scene is missing. The drift source includes sediment on the slabs and spatial variation in the fraction of iron-stained grains. The statue looks like aged bronze. The actual shader specifies a copper conductor, patina and curvature variation.

| File | What changes |
| --- | --- |
| `bank.vx` | The camera keeps the original position, orientation and 7.835 m axial cheek focus. Only the lens, gate and output settings change. |
| `traces.vx` | The same view with overhead oak beams and faint lime paint on the original unlined wall. The roof can affect lighting even outside the frame. |
| `low.vx` | The same materials and illumination as Traces, with the eye lowered from 2.12 m to 1.41 m, moved closer and aimed toward the head. Focus follows the same cheek landmark. |

The studies preserve the Kloofendal HDR sky at 198°, heated air, 10,020 instances and reclining scan. They use the same 5× [anamorphic prescription](../../data/lenses/README.md) as [Gold in Sand](gold-focus.md), with a 154 mm gate, 17.5 mm iris and fixed gain of 360. A rectangular film sample integrates the 1.4× expansion directly. The native 4096 × 1716 image needs no additional horizontal stretch. These are RGB studies at the d-line lens settings.

Use the two-worker build described in [Gold in Sand](gold-focus.md). The 640 × 268 tests approximate the native aspect to within 0.05%. They compare staging and shadow placement. At three samples per pixel the denoiser can smooth the patina and fine grains.

~~~sh
dir=images/brutalist/fallen-scope/precision
for name in bank traces low
do
    build-court/vxR -r -scene "$dir/$name.vx" --accel bvh --quiet \
        --res 640x268 --samples 3 --threads 2 --seed 271828 --rng path \
        --stats-out "$dir/$name-test.json" --out "$PWD/$dir/$name-test.png" || break
done
~~~

The bank composition gives the strongest unbroken diagonal from the sand to the stairs. Traces keeps this diagonal while the wall paint is barely visible. The low view brings the ear, eyes and mouth forward at the expense of the drapery on the left. Keep the single sky and try the separate 16-bit [print](../../tools/court_print.cpp) for the bright reflection across the chest before changing the metal.
