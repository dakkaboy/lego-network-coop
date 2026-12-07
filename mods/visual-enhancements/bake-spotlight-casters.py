import argparse
import math
import struct
from pathlib import Path


def casters(data):
    class_offset = data.find(b"DeferredLight\0")
    if class_offset < 0:
        return
    header = data.index(b"OLST\0\0\0", class_offset)
    count, = struct.unpack_from("<H", data, header + 7)
    cursor = header + 9
    for _ in range(count):
        size, = struct.unpack_from("<I", data, cursor)
        if size < 38 or cursor + size > len(data):
            raise ValueError("Invalid deferred light record")
        record = data[cursor:cursor + size]
        cursor += size
        if record[4:13] != b"\x05\0\0\0MOBJ\0" or record[26:30] != b"PRM\0":
            raise ValueError("Unknown deferred light layout")
        label = 38 + struct.unpack_from("<I", record, 30)[0]
        name_size, = struct.unpack_from("<I", record, label)
        fields = record[label + 4 + name_size + 65:]
        if len(fields) < 30:
            raise ValueError("Truncated deferred light")
        version, kind = struct.unpack_from("<II", fields, 1)
        if version not in (3, 4) or kind != 2 or not fields[9]:
            continue
        position = struct.unpack_from("<3f", fields, 18)
        if all(map(math.isfinite, position)):
            # Terrain is represented by the world and terrain instances. The
            # specials mask covers separately animated character instances.
            mask = (3 if fields[16] else 0) | (4 if fields[17] else 0)
            yield (*position, mask)


def main():
    parser = argparse.ArgumentParser(description="Export spotlight caster flags from installed level assets")
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    args.destination.mkdir(parents=True, exist_ok=True)
    for source in sorted(args.source.glob("*_lighting.led")):
        rows = list(casters(source.read_bytes()))
        if rows:
            target = args.destination / (source.stem.removesuffix("_lighting") + ".spotcasters")
            target.write_text(
                "".join(f"{x:.9g} {y:.9g} {z:.9g} {mask}\n" for x, y, z, mask in rows),
                encoding="ascii",
            )
            print(target.name, len(rows))


if __name__ == "__main__":
    main()
