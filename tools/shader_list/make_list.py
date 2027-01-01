# SPDX-License-Identifier: BSD-3-Clause
"""Makes src/data/shader_list.bin (format: src/gow2_shader_list_core.h).

make_list.py <output of find_shaders> <a phone's 4D53082D.xsh> <its 4D53082D.fbo.signs.vk.xpso> <shader_list.bin>
             [<the .xpso of a new player after the first level>]

The list says where the shaders lie in the player's own files and which pipelines use them. It holds no shader.
The pipelines are sorted, most needed first: a slow phone prepares only the beginning at its first start.
"""
import collections
import struct
import sys
import zlib

RECORD_KEY = struct.Struct("<QQQQQ")  # checksum, vertex shader and its variant, pixel shader and its variant


# The campaign in about the order it is played. Anything else (multiplayer) comes after it.
LEVELS = ["Base", "Tutorial", "Hospital", "Assault", "Landown", "Rescue", "Sinkhole", "Riftworm", "Outpost",
          "MountKadar", "Leviathan", "Forest", "Nexis", "Maria", "Tunnels", "Palace", "Escape", "Intervention",
          "Jacinto", "Hydra", "Closure", "Credits"]
RANK = {name: i for i, name in enumerate(LEVELS)}


def level_rank(package):
    """Base is what every level loads."""
    name = package.replace("\\", "/").split("/")[-1].split(".")[0]
    if name.startswith("SP_"):
        return RANK.get(name.split("_")[1].replace("Intro", ""), len(LEVELS))
    base = name in ("Engine", "GearStart", "GearGame", "GearGame_P") or name.startswith("GlobalShaderCache")
    return 0 if base else len(LEVELS)


def choose_places(lines):
    """The place with the fewest changed words; among those, one in a block that serves many shaders."""
    places = collections.defaultdict(list)
    for line in lines:
        p = line.split()
        words = tuple((int(i), int(v, 16)) for i, v in (w.split(":") for w in p[7:]))
        places[int(p[0], 16)].append((len(words), p[4], int(p[5]), int(p[6]), int(p[1]), int(p[2]), words))
    for key, found in places.items():
        least = min(x[0] for x in found)
        places[key] = [x for x in found if x[0] == least]
    block = lambda x: (x[1], x[2], x[3] >> 17 if x[2] != 0xFFFFFFFF else 0)
    chosen, left = {}, set(places)
    while left:
        serves = collections.defaultdict(set)
        for key in left:
            for x in places[key]:
                serves[block(x)].add(key)
        # Many blocks at a time keeps this quick; the result is near enough to the smallest one.
        for name in sorted(serves, key=lambda b: (-len(serves[b]), b))[:40]:
            for key in sorted(serves[name] & left):
                chosen[key] = min(x for x in places[key] if block(x) == name)
                left.discard(key)
    return chosen, len({block(x) for x in chosen.values()})


def main():
    with open(sys.argv[1]) as f:
        lines = f.readlines()
    chosen, blocks = choose_places(lines)
    ranks = {}
    for line in lines:
        p = line.split()
        key = int(p[0], 16)
        ranks[key] = min(ranks.get(key, len(LEVELS)), level_rank(p[4]))
    with open(sys.argv[2], "rb") as f:
        shader_head = f.read(8)
    with open(sys.argv[3], "rb") as f:
        head, body = f.read(12), f.read()
    size = 98  # one pipeline record
    assert len(body) % size == 0, "record size"
    records, dropped = [], 0
    for at in range(0, len(body), size):
        _, vertex, _, pixel, _ = RECORD_KEY.unpack_from(body, at)
        if vertex in chosen and (not pixel or pixel in chosen):
            records.append(body[at:at + size])
        else:
            dropped += 1
    new_player = set()
    if len(sys.argv) > 5:
        with open(sys.argv[5], "rb") as f:
            f.seek(12)
            new_player = {record[:8] for record in iter(lambda: f.read(size), b"")}

    def importance(record):
        _, vertex, _, pixel, _ = RECORD_KEY.unpack_from(record)
        return -1 if record[:8] in new_player else ranks[pixel or vertex]

    records.sort(key=importance)  # keeps the order of first use within a level
    packages = sorted({x[1] for x in chosen.values()})
    index = {name: i for i, name in enumerate(packages)}
    entries, words = [], []
    for key, x in sorted(chosen.items(), key=lambda e: (index[e[1][1]], e[1][2], e[1][3])):
        count, name, chunk, offset, pixel, dwords, changed = x
        entries.append(struct.pack("<QIIHHH", key, chunk, offset, index[name], dwords | pixel << 15, count))
        words += [struct.pack("<HI", i, v) for i, v in changed]
    names = b"".join(bytes([len(p)]) + p.encode() for p in packages)
    data = names + b"".join(entries) + b"".join(words) + b"".join(records)
    header = struct.pack("<8I", 0x4C533247, 1, zlib.crc32(data), len(packages), len(entries), len(words), len(records), size)
    with open(sys.argv[4], "wb") as f:
        f.write(header + shader_head + head + data)
    print(f"{len(entries)} shaders in {len(packages)} files ({blocks} blocks), {len(words)} set words, "
          f"{len(records)} pipelines ({dropped} left out), {len(header) + 20 + len(data)} bytes")


main()
