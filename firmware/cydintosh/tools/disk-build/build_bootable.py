#!/usr/bin/env python3
"""Build a bootable cydintosh disk for the CYD.

Starts from system3.dsk (Apple System 3.2, bootable). Injects the cydintosh
apps from cyd_800k.dsk AND any FleetStatus.bin (MacBinary) found in the
FleetStatusApp build directory. Writes a hybrid bootable+apps disk to
../../data/disk.img.

NOTE: machfs's write(bootable=True) does NOT actually generate boot blocks.
We work around this by reading apps INTO the system disk (which keeps its
own boot blocks intact through the read), then preserving boot blocks
manually after machfs writes.
"""

import os
from machfs import Volume, File

SRC_SYSTEM = "system3.dsk"
SRC_APPS = "../../cyd_800k.dsk"
FLEET_BIN = "../../mac-app/FleetStatusApp/build/FleetStatus.bin"
DST = "../../data/disk.img"
SIZE = 800 * 1024


def parse_macbinary(path):
    """Parse a MacBinary II file. Returns (name, type, creator, data_fork, rsrc_fork)."""
    with open(path, "rb") as f:
        hdr = f.read(128)
        if hdr[0] != 0:
            raise ValueError(f"{path}: bad MacBinary header (byte 0 != 0)")
        name_len = hdr[1]
        name = hdr[2 : 2 + name_len].decode("mac-roman")
        file_type = hdr[65:69]
        creator = hdr[69:73]
        flags_hi = hdr[73]
        data_len = int.from_bytes(hdr[83:87], "big")
        rsrc_len = int.from_bytes(hdr[87:91], "big")
        # Data fork rounded up to 128-byte boundary
        data = f.read(data_len)
        pad = (128 - (data_len % 128)) % 128
        f.read(pad)
        rsrc = f.read(rsrc_len)
    return name, file_type, creator, data, rsrc, flags_hi


print(f"Reading system disk: {SRC_SYSTEM}")
sysvol = Volume()
with open(SRC_SYSTEM, "rb") as f:
    sysvol.read(f.read())
print(f"  Volume: {sysvol.name!r}, top-level: {list(sysvol.keys())}")

print(f"\nReading apps disk: {SRC_APPS}")
appvol = Volume()
with open(SRC_APPS, "rb") as f:
    appvol.read(f.read())
print(f"  Volume: {appvol.name!r}, top-level: {list(appvol.keys())}")

UPSTREAM_APPS = ["CydCtl", "Weather", "WiFi"]
for app in UPSTREAM_APPS:
    if app in appvol:
        print(f"  Injecting upstream {app!r}")
        sysvol[app] = appvol[app]

if os.path.exists(FLEET_BIN):
    print(f"\nReading FleetStatus MacBinary: {FLEET_BIN}")
    name, ftype, creator, data, rsrc, flags_hi = parse_macbinary(FLEET_BIN)
    print(f"  Name: {name!r}, type: {ftype!r}, creator: {creator!r}")
    print(f"  Data fork: {len(data)} bytes, rsrc fork: {len(rsrc)} bytes, flags_hi: 0x{flags_hi:02x}")
    f = File()
    f.type = ftype
    f.creator = creator
    f.data = data
    f.rsrc = rsrc
    f.flags = flags_hi << 8
    sysvol[name] = f
    print(f"  Injected {name!r} into system volume")
else:
    print(f"\nNOT FOUND: {FLEET_BIN} — build it first with mac-app/FleetStatusApp/build.sh")

# Rename volume
sysvol.name = "Cyd"

print(f"\nFinal top-level: {list(sysvol.keys())}")
print(f"\nWriting disk: {DST}")
out = sysvol.write(size=SIZE, bootable=True, desktopdb=True)
out = bytearray(out)

# Restore boot blocks from system3.dsk (machfs zeroes them despite bootable=True)
with open(SRC_SYSTEM, "rb") as f:
    sys_bootblocks = f.read(1024)
out[0:1024] = sys_bootblocks

# Also patch drFndrInfo (blessed System Folder ID) — copy from system3.dsk MDB
# This points the Mac at the blessed folder containing System + Finder.
# In system3.dsk, drFndrInfo[0] = 0x00000003 (System Folder CNID).
with open(SRC_SYSTEM, "rb") as f:
    sys_data = f.read()
# MDB is at offset 0x400; drFndrInfo is offset 92 within VIB after the 2-byte sig.
# Conservative: copy the whole 32-byte drFndrInfo block.
out[0x400 + 92 : 0x400 + 124] = sys_data[0x400 + 92 : 0x400 + 124]

with open(DST, "wb") as f:
    f.write(bytes(out))

print(f"  Wrote {len(out)} bytes")
with open(DST, "rb") as f:
    sig = f.read(2)
print(f"  Boot signature: {sig.hex()} {'(LK OK)' if sig == b'LK' else '(MISSING)'}")
