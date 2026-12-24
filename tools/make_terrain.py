"""
Waymarks, the land: joins the Copernicus 90 m elevation squares into one grid.

    python make_terrain.py <folder of Copernicus GLO-90 .tif squares> <out.bin>

Writes "SKT1", then int32 west, north (degrees), columns, rows, then int16
decimetres row by row from the north-west corner (1200 to a degree; -32768 where
there is no square, which is open sea). make_maptiles.swift reads it. Needs numpy.
"""
import re
import struct
import sys
import zlib
from pathlib import Path

import numpy as np


def square(path):
    """One float32 GeoTIFF: 1200 x 1200, one 2048-pixel tile, deflate, floating-point predictor."""
    b = path.read_bytes()
    o, = struct.unpack("<I", b[4:8])
    n, = struct.unpack("<H", b[o:o + 2])
    t = {}
    for i in range(n):
        tag, kind, count, value = struct.unpack("<HHII", b[o + 2 + i * 12:o + 14 + i * 12])
        t[tag] = value & 0xFFFF if kind == 3 and count == 1 else value
    assert (t[256], t[257], t[322], t[323], t[317]) == (1200, 1200, 2048, 2048, 3), path
    raw = np.frombuffer(zlib.decompress(b[t[324]:t[324] + t[325]]), np.uint8).reshape(2048, 2048 * 4)
    raw = np.cumsum(raw, axis=1, dtype=np.uint8)            # undo the byte differences
    raw = raw.reshape(2048, 4, 2048).transpose(0, 2, 1)     # bytes were split into planes, highest first
    return np.frombuffer(raw[:1200, :1200].tobytes(), ">f4").reshape(1200, 1200)


def main():
    files = {}
    for f in Path(sys.argv[1]).glob("*_DEM.tif"):
        m = re.search(r"_N(\d\d)_00_E(\d\d\d)_", f.name)
        files[int(m[1]), int(m[2])] = f
    south, north = min(k[0] for k in files), max(k[0] for k in files) + 1
    west, east = min(k[1] for k in files), max(k[1] for k in files) + 1
    grid = np.full(((north - south) * 1200, (east - west) * 1200), -32768, np.int16)
    for (la, lo), f in files.items():
        y, x = (north - la - 1) * 1200, (lo - west) * 1200
        grid[y:y + 1200, x:x + 1200] = np.round(square(f) * 10)
    with open(sys.argv[2], "wb") as o:
        o.write(b"SKT1" + struct.pack("<4i", west, north, grid.shape[1], grid.shape[0]) + grid.astype("<i2").tobytes())
    land = grid[grid > -32768]
    print(f"{west}-{east} E, {south}-{north} N, {grid.shape}, {land.min() / 10} to {land.max() / 10} m")


if __name__ == "__main__":
    main()
