#!/usr/bin/env python3
"""Rebuilds the battlefield and the scattered obstacles of Scenes/main.json.

Everything it creates lives under the "Battlefield" and "Obstacles" entities (plus the
"NavMesh" surface), so running it again replaces them and leaves the rest of the scene alone.
Obstacles are static box colliders on layer 0, which is what the navmesh is baked from.
"""
import json
import math
import random
from pathlib import Path

SCENE = Path(__file__).resolve().parent.parent / "Scenes" / "main.json"
GENERATED = ("Battlefield", "Obstacles", "NavMesh")

FLOOR = -0.475          # top of the ground box
ARENA = (0.0, -18.0)    # field centre, ahead of the player start
FIELD = (20.0, 30.0)    # width (x), length (z)
GROUND_SIZE = 260.0     # the navmesh bake rejects much larger floors

GRASS = [0.16, 0.36, 0.12, 1.0]
DIRT = [0.50, 0.34, 0.18, 1.0]
LINE = [0.90, 0.90, 0.86, 1.0]
STONE = [0.36, 0.36, 0.38, 1.0]
ROCK = [0.28, 0.25, 0.22, 1.0]
BARK = [0.26, 0.15, 0.07, 1.0]
LEAVES = [0.07, 0.24, 0.09, 1.0]


def material(color):
    return {"default": False, "albedoFactor": color, "roughnessFactor": 0.92, "metalnessFactor": 0.0}


def yaw(angle):
    return [math.cos(angle / 2), 0.0, math.sin(angle / 2), 0.0]  # w, x, y, z


def entity(name, parent, position=(0, 0, 0), scale=(1, 1, 1), angle=0.0, mesh=None,
           color=None, solid=False):
    out = {
        "name": name,
        "transform": {"position": [round(v, 3) for v in position],
                      "scale": [round(v, 3) for v in scale],
                      "rotation": [round(v, 5) for v in yaw(angle)]},
    }
    if parent is not None:
        out["childOf"] = parent
    if mesh:
        out["mesh"] = {"primitive": mesh, "castShadows": True}
        out["material"] = material(color)
    if solid:
        out["rigidBody"] = {"motion": "Static", "shape": "Box", "halfExtents": [0.5, 0.5, 0.5],
                            "radius": 0.5, "height": 1.0, "mass": 1.0, "friction": 0.6,
                            "restitution": 0.0, "collisionLayer": 0, "collideWithLayers": 65535,
                            "isSensor": False, "centerOffset": [0.0, 0.0, 0.0]}
    return out


class Builder:
    def __init__(self, entities):
        self.entities = entities

    def add(self, *args, **kwargs):
        self.entities.append(entity(*args, **kwargs))
        return len(self.entities) - 1

    def box(self, name, parent, x, z, size, color, angle=0.0, solid=True, lift=0.0):
        width, height, depth = size
        return self.add(name, parent, (x, FLOOR + lift + height / 2, z), size, angle,
                        "Cube", color, solid)


def battlefield(b):
    root = b.add("Battlefield", None)
    cx, cz = ARENA
    width, length = FIELD

    def paint(name, x, z, w, d, color, lift):
        # Flat decals: no collider, so they never affect physics or the navmesh.
        b.box(name, root, x, z, (w, 0.02, d), color, solid=False, lift=lift)

    paint("Field", cx, cz, width, length, DIRT, 0.0)
    for side in (-1, 1):
        paint("Sideline", cx + side * width / 2, cz, 0.25, length + 0.25, LINE, 0.01)
        paint("Endline", cx, cz + side * length / 2, width + 0.25, 0.25, LINE, 0.01)
        # Trainer box behind each end line.
        z = cz + side * (length / 2 + 1.8)
        for dx in (-2.0, 2.0):
            paint("TrainerBoxSide", cx + dx, z, 0.18, 2.4, LINE, 0.01)
        paint("TrainerBoxBack", cx, z + side * 1.2, 4.18, 0.18, LINE, 0.01)
    paint("Halfway", cx, cz, width, 0.25, LINE, 0.01)
    segments = 32
    for i in range(segments):
        a = i * math.tau / segments
        b.box("CenterCircle", root, cx + math.cos(a) * 4.0, cz + math.sin(a) * 4.0,
              (0.22, 0.02, 4.0 * math.tau / segments + 0.05), LINE, angle=-a, solid=False, lift=0.012)

    # Low walls along the long sides, with gaps to walk (and path) through.
    for side in (-1, 1):
        x = cx + side * (width / 2 + 2.5)
        for dz in (-11.0, 0.0, 11.0):
            b.box("ArenaWall", root, x, cz + dz, (0.8, 1.6, 6.5), STONE)
    # Corner pillars.
    for sx in (-1, 1):
        for sz in (-1, 1):
            x, z = cx + sx * (width / 2 + 2.5), cz + sz * (length / 2 + 2.5)
            b.box("ArenaPillar", root, x, z, (1.2, 3.2, 1.2), STONE)
            b.box("ArenaPillarCap", root, x, z, (1.6, 0.3, 1.6), LINE, solid=False, lift=3.2)
    # Cover inside the field, mirrored so neither side has the advantage.
    for sign in (-1, 1):
        b.box("FieldRock", root, cx + sign * 5.0, cz + sign * 7.0, (2.2, 1.7, 1.8), ROCK,
              angle=0.5 * sign)


def obstacles(b, keep_clear):
    root = b.add("Obstacles", None)
    rng = random.Random(151)
    placed = []  # (x, z, radius)
    cx, cz = ARENA

    def free(x, z, radius):
        if abs(x - cx) < FIELD[0] / 2 + 6 + radius and abs(z - cz) < FIELD[1] / 2 + 6 + radius:
            return False
        if any(math.hypot(x - px, z - pz) < radius + clear for px, pz, clear in keep_clear):
            return False
        # Leave a corridor wide enough for two Pokemon between obstacles.
        return all(math.hypot(x - px, z - pz) > radius + pr + 2.5 for px, pz, pr in placed)

    def scatter(count, radius, build):
        done = 0
        for _ in range(count * 60):
            if done == count:
                return
            x, z = rng.uniform(-70, 75), rng.uniform(-90, 85)
            if free(x, z, radius):
                placed.append((x, z, radius))
                build(x, z, rng.uniform(0, math.tau))
                done += 1
        raise SystemExit(f"only placed {done} of {count} obstacles")

    def tree(x, z, angle):
        height = rng.uniform(2.4, 3.2)
        b.box("TreeTrunk", root, x, z, (0.8, height, 0.8), BARK, angle=angle)
        crown = rng.uniform(2.6, 3.6)
        b.add("TreeCrown", root, (x, FLOOR + height + crown / 2 - 0.3, z), (crown, crown, crown),
              0.0, "Cone", LEAVES)

    def rock(x, z, angle):
        b.box("Rock", root, x, z, (rng.uniform(1.6, 3.2), rng.uniform(1.2, 2.2),
                                   rng.uniform(1.4, 2.8)), ROCK, angle=angle)

    def log(x, z, angle):
        b.box("Log", root, x, z, (rng.uniform(3.5, 6.0), 0.9, 0.9), BARK, angle=angle)

    def wall(x, z, angle):
        # An L-shaped ruin: forces a real detour instead of a sidestep.
        length = rng.uniform(5.0, 7.0)
        b.box("RuinWall", root, x, z, (length, 1.8, 0.8), STONE, angle=angle)
        ex, ez = math.cos(angle) * (length / 2 - 0.4), -math.sin(angle) * (length / 2 - 0.4)
        px, pz = math.sin(angle) * 1.8, math.cos(angle) * 1.8
        b.box("RuinWall", root, x + ex + px, z + ez + pz, (0.8, 1.8, 3.6), STONE, angle=angle)

    scatter(10, 4.6, wall)
    scatter(36, 1.9, rock)
    scatter(14, 3.0, log)
    scatter(60, 1.8, tree)

    edge = GROUND_SIZE / 2 - 1.0
    for side in (-1, 1):
        b.box("Boundary", root, side * edge, 0.0, (1.0, 2.5, GROUND_SIZE), STONE)
        b.box("Boundary", root, 0.0, side * edge, (GROUND_SIZE - 3.0, 2.5, 1.0), STONE)


def without_generated(entities):
    """Drops previously generated subtrees and remaps childOf / entity-reference indices."""
    drop = set()
    for i, e in enumerate(entities):
        if e["name"] in GENERATED and e.get("childOf") is None or e.get("childOf") in drop:
            drop.add(i)
    remap, kept = {}, []
    for i, e in enumerate(entities):
        if i not in drop:
            remap[i] = len(kept)
            kept.append(e)
    for e in kept:
        if e.get("childOf") is not None:
            e["childOf"] = remap[e["childOf"]]
        for component in e.get("userComponents") or []:
            for prop in component["properties"]:
                if prop["kind"] == "Entity" and (prop.get("intValue") or -1) >= 0:
                    prop["intValue"] = remap.get(prop["intValue"], -1)
    return kept


def main():
    scene = json.loads(SCENE.read_text())
    entities = without_generated(scene["entities"])

    ground = next(e for e in entities if e["name"] == "Ground")
    ground["transform"]["scale"][0] = ground["transform"]["scale"][2] = GROUND_SIZE
    ground["material"] = material(GRASS)

    # Spawn centres are each Pokemon's "home", so they must stay reachable.
    keep_clear = [(0.0, 2.0, 12.0)]
    keep_clear += [(e["transform"]["position"][0], e["transform"]["position"][2], 6.0)
                   for e in entities if e["name"].startswith("Spawn") and e["name"] != "Spawns"]

    b = Builder(entities)
    battlefield(b)
    obstacles(b, keep_clear)
    surface = entity("NavMesh", None)
    surface["navMeshSurface"] = {
        "agentRadius": 0.5, "agentHeight": 1.2, "agentMaxClimb": 0.3, "agentMaxSlopeDegrees": 45.0,
        "cellSize": 0.3, "cellHeight": 0.1, "maxEdgeLength": 12.0, "maxSimplificationError": 1.3,
        "minRegionArea": 8, "mergeRegionArea": 20, "maxVerticesPerPoly": 6,
        "detailSampleDistance": 6.0, "detailSampleMaxError": 1.0,
        "includeLayers": 1, "drawDebug": False,
    }
    entities.append(surface)

    scene["entities"] = entities
    SCENE.write_text(json.dumps(scene, indent=2) + "\n")
    print(f"{SCENE.name}: {len(entities)} entities")


if __name__ == "__main__":
    main()
