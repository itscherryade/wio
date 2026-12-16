# SPDX-License-Identifier: GPL-2.0-or-later
"""Inspect the ARM64 Mach-O and verify the ad hoc signature page hashes."""
import hashlib
import struct
import sys
from pathlib import Path

data = Path(sys.argv[1]).read_bytes()
magic, cpu, _, kind, commands = struct.unpack_from("<5I", data)
assert (magic, cpu, kind) == (0xFEEDFACF, 0x100000C, 2)
pos = 32
signature = minimum = None
libraries = []
for _ in range(commands):
    cmd, size = struct.unpack_from("<II", data, pos)
    if cmd == 0x32:  # LC_BUILD_VERSION
        platform, minimum = struct.unpack_from("<II", data, pos + 8)
        assert platform == 1
    if cmd == 12:  # LC_LOAD_DYLIB
        libraries.append(data[pos + 24:pos + size].split(bytes(1))[0])
    if cmd == 0x1D:  # LC_CODE_SIGNATURE
        signature = struct.unpack_from("<I", data, pos + 8)[0]
    pos += size
assert minimum == 15 << 16
assert libraries == [b"/usr/lib/libSystem.B.dylib"]
assert signature and struct.unpack_from(">I", data, signature)[0] == 0xFADE0CC0
directory = signature + struct.unpack_from(">I", data, signature + 16)[0]
magic, _, _, flags, offset, _, _, count, limit = struct.unpack_from(">9I", data, directory)
width, algorithm, _, shift = struct.unpack_from("4B", data, directory + 36)
assert magic == 0xFADE0C02 and flags & 2 and algorithm == 2 and width == 32
page = 1 << shift
assert limit == signature and count == (limit + page - 1) // page
for index in range(count):
    start = directory + offset + width * index
    chunk = data[index * page:min((index + 1) * page, limit)]
    assert data[start:start + width] == hashlib.sha256(chunk).digest()
print("Verified macOS 15 ARM64 executable and ad hoc signature")
