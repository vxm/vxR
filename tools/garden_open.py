"""Keep only the carved tiger grid in the current Garden composition."""
import re

from instance_garden import node


def open_court(scene):
    """Remove the side screens, floor reliefs, grid ornaments and foreground urn."""
    def keep(match):
        block, name, kind = match[0], match[1], match[2]
        if kind == "Grid" and name != "tiger_blocks":
            return ""
        if kind in {"GridGeometry", "GridCut", "Fractal"} and 'grid = "tiger_blocks"' not in block:
            return ""
        # The small gilt ball was suspended inside the carved grid.
        if name == "evening_star" or name.startswith("vessel_"):
            return ""
        # Terminate the fence behind the bronze head. The old side screen
        # used to hide the exposed right edge. Move pins and rails with it.
        if name in {"pickets0", "pickets1", "pickets2", "rails", "pins"}:
            return block.replace(" 0 -1.93 0 1]", " 1.48 -2.32 0 1]")
        return block

    scene = re.sub(r'\nnode\n\{\nname = "([^"]+)"\ntype = "vx(\w+)"[^}]*\}\n', keep, scene)
    if scene.count('type = "vxGrid"') != 1 or scene.count('grid = "tiger_blocks"') != 5:
        raise ValueError("Expected the carved tiger, seat and three openings")
    # The sculpted tiger behind the sphere used to sit on the terrace.
    # Continue the existing onyx drum from the floor up to its gold fillet.
    if 'name = "terrace_onyx"' not in scene:
        scene += node("terrace_onyx", "Cylinder",
                      transform="1 0 0 0 0 1 0 0 0 0 1 0 -2.332 -0.3890673913 0.762 1",
                      radius=.668, height=.6218652174, color=(12, 15, 14),
                      shader="onyx", bevelRadius=.015)
    return scene
