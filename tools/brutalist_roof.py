"""Build the matched Sun Court roof scenes at depths 0, 10 and 20."""
import brutalist as base


def main():
    scene = (base.OUT / "measured.vx").read_text()
    if scene.count("rayDepth = 10") != 1:
        raise ValueError("Expected the ten-bounce Sun Court reference")

    roof = base.Concrete()
    # Rest two runs of slab on the existing transverse beams. The 2.8 m
    # longitudinal opening projects a diagonal band across the stairs.
    # Stagger the other two openings to light the sand and a single pier.
    for x0, x1, z0, z1 in [(-13.8, -4.8, -11, -3.95), (-13.8, -4.8, -1.15, 32),
                           (-2, 7.6, -11, -2.45), (-2, 7.6, -.12, 32)]:
        roof.box(x0, x1, 10.72, 11.48, z0, z1)
    # Close the distant gap above the back wall. A deep fascia on the
    # sunward side shades the near corner of the sand bed.
    roof.box(-3.2, 7.6, 9.5, 10.72, 31, 32)
    roof.box(-13.8, -13.04, 8.6, 10.72, -11, -3.95)
    covered = scene + roof.write("roof", (102, 102, 98))
    (base.OUT / "roof.vx").write_text(covered)
    (base.OUT / "roof-direct.vx").write_text(covered.replace("rayDepth = 10", "rayDepth = 0"))
    (base.OUT / "roof-20.vx").write_text(covered.replace("rayDepth = 10", "rayDepth = 20"))


if __name__ == "__main__":
    main()
