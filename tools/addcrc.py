#!/usr/bin/env python3
"""Append the CRC that the bootloader checks to a firmware .bin (see src/image.h)."""
import binascii, pathlib, struct, sys

path = pathlib.Path(sys.argv[1])
data = path.read_bytes()
magic, size = struct.unpack_from("<4sI", data, 0x150)
if magic != b"T49A" or size != len(data):
    sys.exit(f"{path}: bad header (magic {magic}, size {size}, file {len(data)})")
path.write_bytes(data + struct.pack("<I", binascii.crc32(data)))
