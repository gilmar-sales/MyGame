"""Generates Resources/Prefabs/Gen1/NNN_Name.prefab for the 18 new Gen1 species.

Each prefab is cloned from Resources/Prefabs/Gen1/007_Squirtle.prefab:
  * a root entity named NNN_Name with an animator on the species GLB, scaled so that the
    model's world height equals the species target height (clamped by the footprint rule);
  * one child per mesh primitive that is part of the visible model, with mesh.index = the
    primitive's index in the flattened list of every primitive of every glTF mesh, and a
    material whose albedo is the PNG the glTF material's baseColorTexture resolves to.

Skipped primitives still count in the numbering: Icosphere, WGT_* and *_Original meshes (by
mesh name or by the name of the node that references them), and, in a skinned model, any
primitive without JOINTS_0 (ground planes and studio helpers).

Usage (from the repository root):
    python -I tools/make_pokemon_prefabs.py            # writes the 18 prefabs and prints the table
    python -I tools/make_pokemon_prefabs.py --dry-run  # prints the table only

The 4 existing prefabs are never written. Materials are embedded in each prefab; the
registry Resources/Materials/library.json is not touched (see the report in the summary).
"""
import argparse
import copy
import hashlib
import json
import math
import os
import re
import struct
import sys

TEMPLATE = "007_Squirtle"
PROTECTED = {"001_Bulbasaur", "004_Charmander", "007_Squirtle", "016_Pidgey"}
MAX_FOOTPRINT = 1.3  # max(width X, depth Z) of the root in world meters

# (prefab base name == GLB base name, target world height in meters)
SPECIES = [
    ("010_Caterpie", 0.42),
    ("013_Weedle", 0.42),
    ("019_Rattata", 0.45),
    ("021_Spearow", 0.50),
    ("023_Ekans", 0.55),
    ("025_Pikachu", 0.58),
    ("027_Sandshrew", 0.62),
    ("029_Nidoran_F", 0.55),
    ("032_Nidoran_M", 0.60),
    ("037_Vulpix", 0.65),
    ("039_Jigglypuff", 0.60),
    ("043_Oddish", 0.55),
    ("046_Paras", 0.50),
    ("058_Growlithe", 0.70),
    ("060_Poliwag", 0.60),
    ("063_Abra", 0.80),
    ("069_Bellsprout", 0.75),
    ("074_Geodude", 0.55),
]

# Rigs whose rest pose is far from the Idle pose (Ekans stands straight, Geodude spreads its
# arms, the caterpillars curl): the rest-pose bounds give a wrong size, so set the root scale.
SCALE_OVERRIDE = {
    "010_Caterpie": 0.90,
    "013_Weedle": 0.95,
    "023_Ekans": 0.33,
    "074_Geodude": 0.42,
}


def read_glb(path):
    with open(path, "rb") as fh:
        data = fh.read()
    magic, _version, _length = struct.unpack("<4sII", data[:12])
    if magic != b"glTF":
        raise ValueError(f"{path}: not a GLB file")
    offset = 12
    doc = None
    while offset < len(data):
        chunk_len, chunk_type = struct.unpack("<II", data[offset:offset + 8])
        chunk = data[offset + 8:offset + 8 + chunk_len]
        if chunk_type == 0x4E4F534A:  # 'JSON'
            doc = json.loads(chunk.decode("utf-8"))
        offset += 8 + chunk_len
    if doc is None:
        raise ValueError(f"{path}: no JSON chunk")
    return doc


# ---- small 4x4 helpers (column-major, as glTF stores matrices) -------------------------

def mat_identity():
    return [1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0]


def mat_mul(a, b):
    out = [0.0] * 16
    for col in range(4):
        for row in range(4):
            out[col * 4 + row] = sum(a[k * 4 + row] * b[col * 4 + k] for k in range(4))
    return out


def node_local(node):
    if "matrix" in node:
        return [float(v) for v in node["matrix"]]
    t = node.get("translation", [0.0, 0.0, 0.0])
    r = node.get("rotation", [0.0, 0.0, 0.0, 1.0])
    s = node.get("scale", [1.0, 1.0, 1.0])
    x, y, z, w = r
    rot = [
        1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w), 0.0,
        2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w), 0.0,
        2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y), 0.0,
        0.0, 0.0, 0.0, 1.0,
    ]
    for col in range(3):
        for row in range(3):
            rot[col * 4 + row] *= s[col]
    rot[12], rot[13], rot[14] = t
    return rot


def world_matrix(doc, node_index):
    parents = {}
    for i, node in enumerate(doc.get("nodes", [])):
        for child in node.get("children", []):
            parents[child] = i
    matrix = mat_identity()
    current = node_index
    chain = []
    while current is not None:
        chain.append(current)
        current = parents.get(current)
    for idx in reversed(chain):
        matrix = mat_mul(matrix, node_local(doc["nodes"][idx]))
    return matrix


def transform_bounds(matrix, mn, mx):
    corners = [
        (x, y, z)
        for x in (mn[0], mx[0]) for y in (mn[1], mx[1]) for z in (mn[2], mx[2])
    ]
    pts = []
    for x, y, z in corners:
        pts.append([
            matrix[0] * x + matrix[4] * y + matrix[8] * z + matrix[12],
            matrix[1] * x + matrix[5] * y + matrix[9] * z + matrix[13],
            matrix[2] * x + matrix[6] * y + matrix[10] * z + matrix[14],
        ])
    lo = [min(p[i] for p in pts) for i in range(3)]
    hi = [max(p[i] for p in pts) for i in range(3)]
    return lo, hi


# ---- primitive selection ----------------------------------------------------------------

_ORIGINAL = re.compile(r"_original$", re.IGNORECASE)


def mesh_node_names(doc):
    names = {}
    for node in doc.get("nodes", []):
        if "mesh" in node:
            names.setdefault(node["mesh"], node.get("name", ""))
    return names


def collect_primitives(doc):
    """Returns (flat list of dicts, is_skinned_model). Every primitive gets a flat index."""
    meshes = doc.get("meshes", [])
    node_names = mesh_node_names(doc)
    skinned_model = bool(doc.get("skins"))
    flat = []
    index = 0
    for mi, mesh in enumerate(meshes):
        mesh_name = mesh.get("name", "")
        node_name = node_names.get(mi, "")
        for pi, prim in enumerate(mesh.get("primitives", [])):
            reason = None
            if mesh_name == "Icosphere":
                reason = "Icosphere"
            elif mesh_name.startswith("WGT_"):
                reason = "WGT helper"
            elif _ORIGINAL.search(mesh_name) or _ORIGINAL.search(node_name):
                reason = "*_Original"
            elif skinned_model and "JOINTS_0" not in prim.get("attributes", {}):
                reason = "unskinned helper in skinned model"
            flat.append({
                "index": index,
                "mesh": mi,
                "mesh_name": mesh_name,
                "node_name": node_name,
                "prim": prim,
                "skipped": reason,
            })
            index += 1
    return flat, skinned_model


def model_bounds(doc, prims, skinned_model):
    lo = [math.inf] * 3
    hi = [-math.inf] * 3
    for entry in prims:
        if entry["skipped"]:
            continue
        acc = doc["accessors"][entry["prim"]["attributes"]["POSITION"]]
        mn, mx = acc["min"], acc["max"]
        if not skinned_model:
            # Static meshes are placed by their node; skinned meshes ignore it (glTF spec).
            node_idx = next((i for i, n in enumerate(doc.get("nodes", []))
                             if n.get("mesh") == entry["mesh"]), None)
            if node_idx is not None:
                mn, mx = transform_bounds(world_matrix(doc, node_idx), mn, mx)
        for i in range(3):
            lo[i] = min(lo[i], mn[i])
            hi[i] = max(hi[i], mx[i])
    return lo, hi


# ---- materials and textures --------------------------------------------------------------

def albedo_for(doc, prim, base, textures_dir):
    material_index = prim.get("material")
    materials = doc.get("materials", [])
    if material_index is None or material_index >= len(materials):
        return None, None, None
    material = materials[material_index]
    info = material.get("pbrMetallicRoughness", {}).get("baseColorTexture")
    if info is None:
        return material.get("name"), None, material
    texture = doc["textures"][info["index"]]
    source = texture.get("source")
    if source is None:
        source = texture.get("extensions", {}).get("EXT_texture_webp", {}).get("source")
    image = doc["images"][source]
    if "uri" in image:
        png = os.path.basename(image["uri"])
    else:
        png = f"{base}_{image['name']}.png"
    if not os.path.isfile(os.path.join(textures_dir, png)):
        raise FileNotFoundError(f"{base}: texture {png} not found in {textures_dir}")
    return material.get("name"), png, material


def unique_names(names):
    seen = {}
    out = []
    for name in names:
        base = name or "Primitive"
        count = seen.get(base, 0) + 1
        seen[base] = count
        out.append(base if count == 1 else f"{base}_{count}")
    return out


def prefab_guid(prefab_rel, index):
    return hashlib.md5(f"{prefab_rel}#{index}".encode("utf-8")).hexdigest()


# ---- prefab assembly -------------------------------------------------------------------

def build_prefab(base, target, resources, template, notes):
    glb_path = os.path.join(resources, "Models", "Gen1", base + ".glb")
    textures_dir = os.path.join(resources, "Textures", "Gen1")
    doc = read_glb(glb_path)
    prims, skinned = collect_primitives(doc)
    included = [p for p in prims if not p["skipped"]]
    if not included:
        raise ValueError(f"{base}: no primitive left after the skip rules")

    lo, hi = model_bounds(doc, prims, skinned)
    height = hi[1] - lo[1]
    width_x = hi[0] - lo[0]
    depth_z = hi[2] - lo[2]
    scale = target / height
    footprint = max(width_x, depth_z)
    clamped = False
    if footprint * scale > MAX_FOOTPRINT:
        scale = MAX_FOOTPRINT / footprint
        clamped = True
    if base in SCALE_OVERRIDE:
        scale = SCALE_OVERRIDE[base]
        clamped = False

    prefab_rel = f"Prefabs/Gen1/{base}.prefab"
    model_rel = f"Models/Gen1/{base}.glb"
    entities = copy.deepcopy(template["entities"])
    root = copy.deepcopy(entities[0])
    body_tpl = copy.deepcopy(entities[1])

    root["name"] = base
    root["transform"]["position"] = [0.0, 0.0, 0.0]
    root["transform"]["scale"] = [scale, scale, scale]
    root["transform"]["rotation"] = [1.0, 0.0, 0.0, 0.0]
    root["animator"]["modelSource"] = model_rel
    root["animator"]["timeSec"] = 0.0
    out = [root]

    names = unique_names([
        (albedo_for(doc, p["prim"], base, textures_dir)[0] or "")
        for p in included
    ])
    for name, entry in zip(names, included):
        _mat_name, png, material_json = albedo_for(doc, entry["prim"], base, textures_dir)
        child = copy.deepcopy(body_tpl)
        child["name"] = name
        child["transform"]["position"] = [0.0, 0.0, 0.0]
        child["transform"]["scale"] = [1.0, 1.0, 1.0]
        child["transform"]["rotation"] = [1.0, 0.0, 0.0, 0.0]
        child["mesh"]["source"] = model_rel
        child["mesh"]["index"] = entry["index"]
        mat = child["material"]
        mat["albedo"] = f"Textures/Gen1/{png}" if png else None
        mat["metalnessFactor"] = 0.0
        mode = (material_json or {}).get("alphaMode")
        if mode is not None:
            mat["alphaMode"] = mode.lower()
            mat["alphaCutoff"] = float((material_json or {}).get("alphaCutoff", 0.5)) \
                if mode.upper() == "MASK" else 0.0
        mat["guid"] = prefab_guid(prefab_rel, entry["index"])
        out.append(child)

    for p in prims:
        if p["skipped"]:
            notes.append(f"{base}: skipped [{p['index']}] mesh '{p['mesh_name']}' "
                         f"(node '{p['node_name']}'): {p['skipped']}")

    doc_out = {"version": template["version"], "entities": out}
    for child in out[1:]:
        child["childOf"] = 0
    return {
        "base": base,
        "target": target,
        "height": height,
        "width_x": width_x,
        "depth_z": depth_z,
        "scale": scale,
        "clamped": clamped,
        "world_height": height * scale,
        "included": [p["index"] for p in included],
        "skinned": skinned,
        "prefab_rel": prefab_rel,
        "document": doc_out,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--resources", default=None,
                        help="Resources directory (default: <repo>/Resources)")
    parser.add_argument("--dry-run", action="store_true", help="print the table, write nothing")
    args = parser.parse_args()

    repo = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    resources = args.resources or os.path.join(repo, "Resources")
    template_path = os.path.join(resources, "Prefabs", "Gen1", TEMPLATE + ".prefab")
    with open(template_path, "r", encoding="utf-8") as fh:
        template = json.load(fh)

    for base, _ in SPECIES:
        if base in PROTECTED:
            raise SystemExit(f"refusing to touch existing prefab {base}")

    notes = []
    results = []
    for base, target in SPECIES:
        results.append(build_prefab(base, target, resources, template, notes))

    print(f"{'species':<16}{'target':>7}{'modelH':>9}{'wX':>7}{'wZ':>7}{'scale':>9}"
          f"{'worldH':>8}{'prims':>7}  notes")
    for r in results:
        flags = []
        if r["clamped"]:
            flags.append("footprint clamp")
        if r["skinned"]:
            flags.append("skinned")
        print(f"{r['base']:<16}{r['target']:>7.3f}{r['height']:>9.4f}{r['width_x']:>7.3f}"
              f"{r['depth_z']:>7.3f}{r['scale']:>9.5f}{r['world_height']:>8.3f}"
              f"{len(r['included']):>7}  {', '.join(flags)}")
    for line in notes:
        print("note:", line)

    if args.dry_run:
        return
    for r in results:
        path = os.path.join(resources, "Prefabs", "Gen1", r["base"] + ".prefab")
        if os.path.basename(path)[:-len(".prefab")] in PROTECTED:
            raise SystemExit(f"refusing to overwrite {path}")
        with open(path, "w", encoding="utf-8", newline="\n") as fh:
            json.dump(r["document"], fh, indent=2)
            fh.write("\n")
        print("wrote", path)


if __name__ == "__main__":
    sys.exit(main())
