#!/usr/bin/env python3
"""A synthetic RomFS level-3 image for input anchors and startup reads.

Layout per docs/reference/RomFS - 3dbrew.html, "Level 3 Format": the 0x28-byte header, the
directory hash table, the directory metadata table, the file hash table, the file metadata table,
then the file data (16-byte aligned). The hash tables hold one empty bucket each: the guest walks
the tree by its sibling and child links, never by hash. Our own bytes; never committed.

    /one.bin        data [0x000, 0x100)
    /aaa/           (empty directory, the root's first child: the walk must pass it)
    /dir/two.bin    data [0x100, 0x180)
    /dir/three.bin  data [0x180, 0x200)
    /dir/empty.bin  no data (size 0: an anchor on it is refused)

The image starts at byte 0x200 of the written file (argv[1]); argv[2] receives the --romfs text's
"<offset>:<size>" part. Optional child, boy and sound archive sizes
exercise the startup reads and hint. The archives contain only zeros.
"""
import struct
import sys

NONE = 0xFFFFFFFF


def name16(text):
    raw = text.encode("utf-16-le")
    return raw + b"\0" * (-len(raw) % 4), len(raw)


def dir_entry(parent, sibling, child, first_file, name):
    raw, n = name16(name)
    return struct.pack("<6I", parent, sibling, child, first_file, NONE, n) + raw


def file_entry(parent, sibling, offset, size, name):
    raw, n = name16(name)
    return struct.pack("<IIQQII", parent, sibling, offset, size, NONE, n) + raw


# Directory table: root at 0, "aaa" and "dir" after it.
aaa_at = len(dir_entry(0, 0, 0, 0, ""))
dir_at = aaa_at + len(dir_entry(0, 0, 0, 0, "aaa"))
# File table: one.bin, two.bin, three.bin.
one_at = 0
two_at = one_at + len(file_entry(0, 0, 0, 0, "one.bin"))
three_at = two_at + len(file_entry(0, 0, 0, 0, "two.bin"))
empty_at = three_at + len(file_entry(0, 0, 0, 0, "three.bin"))
actor_size = int(sys.argv[3]) if len(sys.argv) > 3 else 0
boy_size = int(sys.argv[4]) if len(sys.argv) > 4 else 0
sound_size = int(sys.argv[5]) if len(sys.argv) > 5 else 0
actor_at = dir_at + len(dir_entry(0, 0, 0, 0, "dir")) if actor_size or sound_size else NONE
dirs = (dir_entry(0, NONE, aaa_at, one_at, "") + dir_entry(0, dir_at, NONE, NONE, "aaa") +
        dir_entry(0, actor_at, NONE, two_at, "dir"))
files = (file_entry(0, NONE, 0x000, 0x100, "one.bin") +
         file_entry(dir_at, three_at, 0x100, 0x80, "two.bin") +
         file_entry(dir_at, empty_at, 0x180, 0x80, "three.bin") +
         file_entry(dir_at, NONE, 0x200, 0, "empty.bin"))
if actor_size:
    sibling = actor_at + len(dir_entry(0, 0, 0, 0, "actor")) if sound_size else NONE
    dirs += dir_entry(0, sibling, NONE, len(files), "actor")
    child = "zelda_link_child_new.zar"
    sibling = len(files) + len(file_entry(actor_at, NONE, 0, 0, child)) if boy_size else NONE
    files += file_entry(actor_at, sibling, 0x200, actor_size, child)
    if boy_size:
        offset = 0x200 + actor_size + (-actor_size % 16)
        files += file_entry(actor_at, NONE, offset, boy_size, "zelda_link_boy_new.zar")
if sound_size:
    sound_at = len(dirs)
    dirs += dir_entry(0, NONE, NONE, len(files), "sound")
    sound_offset = 0x200 + actor_size + (-actor_size % 16) + boy_size + (-boy_size % 16)
    files += file_entry(sound_at, NONE, sound_offset, sound_size, "QueenSound.bcsar")
hash_bucket = struct.pack("<I", NONE)
dir_hash = 0x28
dir_meta = dir_hash + 4
file_hash = dir_meta + len(dirs)
file_meta = file_hash + 4
data = (file_meta + len(files) + 15) & ~15
header = struct.pack("<10I", 0x28, dir_hash, 4, dir_meta, len(dirs), file_hash, 4, file_meta,
                     len(files), data)
image = bytearray(header + hash_bucket + dirs + hash_bucket + files)
image += b"\0" * (data - len(image))
image += bytes((i * 3 + 1) & 0xFF for i in range(0x200))
image += bytes(actor_size)
if boy_size:
    image += bytes((-actor_size % 16) + boy_size)
if sound_size:
    image += bytes(data + sound_offset - len(image) + sound_size)
with open(sys.argv[1], "wb") as out:
    out.write(b"\0" * 0x200 + image)
with open(sys.argv[2], "w") as out:
    out.write("0x200:0x%x\n" % len(image))
