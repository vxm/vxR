"""Import editable viewport representations of supported vxR scene nodes."""
import os
import re
import bpy
from mathutils import Matrix

NODE = re.compile(r'\bnode\s*\{([^{}]*)\}', re.S)
ATTR = re.compile(r'^\s*(\w+)\s*=\s*(\[[^\]]*\]|"[^"]*"|[^\n#]+)', re.M)
BASIS = Matrix(((1, 0, 0, 0), (0, 0, -1, 0), (0, 1, 0, 0), (0, 0, 0, 1)))


def read_nodes(path):
    with open(path, encoding="utf-8") as source:
        content = source.read()
    nodes = []
    for block in NODE.findall(content):
        attrs = {key: value.strip().strip('"') for key, value in ATTR.findall(block)}
        if attrs.get("active", "false").lower() == "true":
            nodes.append(attrs)
    return nodes


def matrix_for(node):
    values = [float(v) for v in node["transform"].strip("[]").split()]
    if len(values) != 16:
        raise ValueError("transform needs 16 numbers")
    # vxR uses row-major storage and row vectors.
    return Matrix([values[i:i + 4] for i in range(0, 16, 4)]).transposed()


def import_scene(context, path):
    nodes = read_nodes(path)
    supported = [n for n in nodes if n.get("type") in ("vxGeometry", "vxGridGeometry", "vxSphere", "vxCylinder")]
    if not supported:
        raise ValueError("No supported geometry found in this scene")
    for node in supported:
        matrix_for(node)
        if node["type"] in ("vxGeometry", "vxGridGeometry"):
            file_path = os.path.abspath(os.path.join(os.path.dirname(path), node.get("filePath", "")))
            if not os.path.isfile(file_path) or not file_path.lower().endswith(".ply"):
                raise ValueError("Missing or unsupported PLY file: " + file_path)
        else:
            float(node["radius"])
            if node["type"] == "vxCylinder":
                float(node["height"])
    collection = bpy.data.collections.new("vxM • " + os.path.basename(path))
    context.scene.collection.children.link(collection)
    created = []
    try:
        for node in supported:
            kind = node["type"]
            if kind in ("vxGeometry", "vxGridGeometry"):
                path_ply = os.path.abspath(os.path.join(os.path.dirname(path), node["filePath"]))
                before = set(bpy.data.objects)
                bpy.ops.wm.ply_import(filepath=path_ply, forward_axis='Y', up_axis='Z')
                imported = list(set(bpy.data.objects) - before)
                if len(imported) != 1:
                    raise RuntimeError("PLY import failed: " + path_ply)
                obj = imported[0]
                created.append(obj)
                obj.matrix_world = BASIS @ matrix_for(node)
            else:
                if kind == "vxSphere":
                    bpy.ops.mesh.primitive_uv_sphere_add(segments=32, ring_count=16, radius=float(node["radius"]))
                else:
                    bpy.ops.mesh.primitive_cylinder_add(vertices=32, radius=float(node["radius"]), depth=float(node["height"]))
                obj = context.object
                created.append(obj)
                # Analytic primitives use only transform origin in vxR.
                transform = matrix_for(node)
                obj.matrix_world = Matrix.Translation((BASIS @ transform.translation.to_4d()).to_3d())
            obj.name = node.get("name", kind)
            obj["vxr_type"] = kind
            obj["vxr_source"] = path
            if kind == "vxGridGeometry":
                obj["vxr_grid"] = node.get("grid", "")
            if "color" in node:
                # Match Node::getColor. A .vx channel is linear and may be fractional.
                color = [max(0.0, min(1.0, float(x) / 256)) for x in node["color"].split()]
                if len(color) == 3:
                    obj.color = (*color, 1)
            for owner in list(obj.users_collection):
                owner.objects.unlink(obj)
            collection.objects.link(obj)
    except Exception:
        for obj in created:
            bpy.data.objects.remove(obj, do_unlink=True)
        bpy.data.collections.remove(collection)
        raise
    return len(created)
