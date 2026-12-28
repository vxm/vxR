"""Generate matched 2 mm Garden studies and a close quartz portrait from one triplet scene."""
import re

from garden_tiger import ROOT, camera, set_camera


def main():
    folder = ROOT / "images/garden_paths"
    folder.mkdir(parents=True, exist_ok=True)
    scene = (ROOT / "scenes/garden_glass/quartz-triplet.vx").read_text()
    # Both folders have the same depth. Only bare mesh filenames move.
    scene = re.sub(r'filePath = "([^/"]+\.ply)"', r'filePath = "../../scenes/garden_glass/\1"', scene)
    for setting in ("stopDiameterMM = 3\n", "sensorGain = 423.35\n"):
        if scene.count(setting) != 1:
            raise ValueError("Check camera settings before recalibrating the Garden stop")
    small = scene.replace("stopDiameterMM = 3\n", "stopDiameterMM = 2\n")
    small = small.replace("sensorGain = 423.35\n", "sensorGain = 952.5375\n")
    (folder / "triplet-2mm.vx").write_text(small)
    box = small.replace('type = "vxCamera"\n', 'type = "vxCamera"\n    pixelFilter = "box"\n')
    (folder / "triplet-2mm-box.vx").write_text(box)

    # Hold paraxial framing and axial throughput at the Garden focus.
    # The four-element system transmits less light at the same stop.
    def four(view, gain):
        return (view.replace('lensModel = "triplet"', 'lensModel = "spherical"\n'
                              '    lensFile = "../../data/lenses/garden-44.lens"')
                .replace("sensorWidthMM = 46.22", "sensorWidthMM = 46.226135742")
                .replace(f"sensorGain = {gain[0]}", f"sensorGain = {gain[1]}"))

    (folder / "garden-44.vx").write_text(four(scene, (423.35, 501.578591615)))
    (folder / "garden-44-box.vx").write_text(four(box, (952.5375, 1128.551831133)))

    # Gain is sensor distance squared divided by curved pupil area
    # and the product of all six axial Fresnel transmission factors.
    pose = camera((-1.05, 2.27, -5.03), (-.10, .71, -.14), 2.58, .016, focus=4.63)
    pose = pose.replace("    thinLens = 1", """    lensModel = "triplet"
    lensMmPerUnit = 85
    sensorWidthMM = 43
    stopDiameterMM = 4.3
    apertureBlades = 7
    bladeRotation = 12
    bladeCurvature = 0.8
    sensorGain = 215.040326995""")
    portrait = set_camera(scene, pose).replace("    numThreads = -1", "    numThreads = 2")
    (folder / "portrait-quartz.vx").write_text(portrait)


if __name__ == "__main__":
    main()
