"""Lists animation clips (name, duration), skins and joint counts of every .glb under a directory.

Usage: python -I tools/glb_clips.py Resources/Models
Used for the clip inventory of plans/03-animacao-inventario.md.
"""
import glob
import json
import os
import struct
import sys


def main(root):
    for path in sorted(glob.glob(os.path.join(root, "**", "*.glb"), recursive=True)):
        with open(path, "rb") as fh:
            data = fh.read()
        length = struct.unpack("<I", data[12:16])[0]
        doc = json.loads(data[20:20 + length])
        accessors = doc.get("accessors", [])
        clips = []
        for anim in doc.get("animations", []):
            dur = max((accessors[s["input"]].get("max", [0])[0] for s in anim["samplers"]), default=0)
            clips.append("%s(%.2f)" % (anim.get("name"), dur))
        skins = doc.get("skins", [])
        joints = sum(len(s["joints"]) for s in skins)
        print(os.path.relpath(path, root).replace(os.sep, "/"), "| skins", len(skins), "joints", joints, "|", ", ".join(clips))


if __name__ == "__main__":
    main(sys.argv[1])
