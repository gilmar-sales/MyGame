"""Limita PNGs a 1024 px no maior lado e recomprime sem perdas. Requer Pillow e libvips (vips)."""
import argparse
import struct
import subprocess
import tempfile
import zlib
from io import BytesIO
from pathlib import Path

from PIL import Image


MAX_SIDE = 1024


def optimize(path, apply):
    source = path.read_bytes()
    with Image.open(BytesIO(source), formats=["PNG"]) as image:
        if getattr(image, "is_animated", False):
            raise ValueError("APNG não suportado")
        resized = max(image.size) > MAX_SIDE
        if resized:
            with tempfile.TemporaryDirectory() as directory:
                output = Path(directory) / "texture.png"
                subprocess.run([
                    "vips", "thumbnail", str(path), f"{output}[compression=9,filter=all]",
                    str(MAX_SIDE), "--size=down", "--no-rotate", "--fail-on=error",
                ], check=True)
                data = output.read_bytes()
            with Image.open(BytesIO(data)) as reduced:
                if max(reduced.size) != MAX_SIDE:
                    raise ValueError("Resolução inválida")
                print(path.name, image.size, "->", reduced.size)
        else:
            data = source
    with Image.open(BytesIO(data), formats=["PNG"]) as original:
        original.verify()
    pos = 8
    blocks = []
    while pos < len(data):
        size, kind = struct.unpack_from(">I4s", data, pos)
        end = pos + size + 12
        if kind == b"acTL":
            raise ValueError("APNG não suportado")
        if kind == b"IDAT":
            if not blocks:
                start = pos
            blocks.append(data[pos+8:end-4])
            stop = end
        pos = end
        if kind == b"IEND":
            break

    raw = zlib.decompress(b"".join(blocks))
    compressed = zlib.compress(raw, 9)
    chunk = b"IDAT" + compressed
    result = (data[:start] + struct.pack(">I", len(compressed)) + chunk
              + struct.pack(">I", zlib.crc32(chunk)) + data[stop:])
    if len(result) >= len(data):
        if not resized:
            print(path, "sem redução")
            return
        result = data
    with Image.open(BytesIO(data)) as before, Image.open(BytesIO(result)) as after:
        if before.tobytes() != after.tobytes() or zlib.decompress(compressed) != raw:
            raise ValueError("Falha na validação")
    if apply:
        with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as tmp:
            tmp.write(result)
        temp = Path(tmp.name)
        try:
            temp.chmod(path.stat().st_mode)
            temp.replace(path)
        finally:
            temp.unlink(missing_ok=True)
    print(path, len(source), "->", len(result), "bytes", "salvo" if apply else "simulação")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("files", nargs="+", type=Path)
    parser.add_argument("--apply", action="store_true", help="salvar reduções de resolução ou tamanho em disco")
    args = parser.parse_args()
    for file in args.files:
        optimize(file.resolve(), args.apply)
