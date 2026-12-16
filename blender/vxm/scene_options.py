"""Scene options edited in Blender without altering the original vxR file."""
import hashlib
import re

NODE = re.compile(r'\bnode\s*\{[^{}]*\}', re.S)
ATTRIBUTE = re.compile(r'^(\s*)([A-Za-z_]\w*)(\s*=\s*)([^\n#]*?)(\s*)$', re.M)


def blocks(content):
    result = []
    for match in NODE.finditer(content):
        attributes = {}
        for field in ATTRIBUTE.finditer(match.group()):
            if field[2] in attributes:
                raise ValueError("Duplicate scene attribute " + field[2])
            attributes[field[2]] = field[4]
        if "name" in attributes and "type" in attributes:
            result.append((match, attributes))
    return result


def fingerprint(content):
    return hashlib.sha256(content.encode("utf-8")).hexdigest()


def load(content, settings):
    parsed = blocks(content)
    if not parsed:
        raise ValueError("No scene nodes found")
    identities = [(a["name"], a["type"]) for _, a in parsed]
    if len(set(identities)) != len(identities):
        raise ValueError("Scene contains duplicate node names and types")
    settings.scene_nodes.clear()
    for _, attrs in parsed:
        node = settings.scene_nodes.add()
        node.node_name = attrs["name"].strip('"')
        node.node_type = attrs["type"].strip('"')
        for key, value in attrs.items():
            field = node.attributes.add()
            field.key = key
            field.value = value
    settings.scene_index = 0
    settings.scene_hash = fingerprint(content)


def apply(content, settings):
    if not settings.scene_hash:
        return content
    if fingerprint(content) != settings.scene_hash:
        raise ValueError("The scene file changed since options were loaded. Reload scene options before rendering.")
    parsed = blocks(content)
    if len(parsed) != len(settings.scene_nodes):
        raise ValueError("Loaded node list no longer matches the scene")
    for (match, attrs), node in reversed(list(zip(parsed, settings.scene_nodes))):
        if (attrs["name"].strip('"'), attrs["type"].strip('"')) != (node.node_name, node.node_type):
            raise ValueError("Scene node order changed. Reload scene options.")
        fields = {}
        for field in node.attributes:
            if not re.fullmatch(r'[A-Za-z_]\w*', field.key) or not field.value.strip() or '\n' in field.value or '#' in field.value:
                raise ValueError("Invalid attribute or value in " + node.node_name)
            if field.key in fields:
                raise ValueError("Duplicate attribute " + field.key)
            fields[field.key] = field.value.strip()
        if fields.get("name") != attrs["name"] or fields.get("type") != attrs["type"]:
            raise ValueError("Node name and type cannot be changed here")
        block = match.group()
        seen = set()
        def replace(field):
            key = field[2]
            if key not in fields:
                return ""
            seen.add(key)
            return field[1] + key + field[3] + fields[key] + field[5]
        block = ATTRIBUTE.sub(replace, block)
        extra = [key for key in fields if key not in seen]
        if extra:
            position = block.rfind('}')
            block = block[:position] + ''.join('    ' + k + ' = ' + fields[k] + '\n' for k in extra) + block[position:]
        content = content[:match.start()] + block + content[match.end():]
    return content
