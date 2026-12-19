#!/usr/bin/env python3
"""Render an STL to a static boot logo for LVGL.

The boot screen used to run the a3d software renderer every frame, which cost
~225 ms per frame on the ESP32-C5 and slowed startup down. This script renders
the model once, offline, into an RGB565A8 blob that the firmware embeds and
shows as a plain `lv_image`.

Output layout (LVGL `LV_COLOR_FORMAT_RGB565A8`):
    width*height RGB565 pixels, native little-endian, then
    width*height alpha bytes.

Usage:
    python scripts/stl_to_boot_logo.py 华字.STL \
        --out-bin main/assets/boot_logo.bin --out-png boot_logo.png \
        --size 240 --yaw 0 --tilt 12 --color ff0000
"""

import argparse
import math
import os
import struct

from PIL import Image, ImageDraw


def read_stl(path):
    """Return [(normal, [p0, p1, p2]), ...] from a binary or ASCII STL."""
    data = open(path, "rb").read()
    if len(data) < 84:
        raise ValueError("STL file is too small")
    count = struct.unpack_from("<I", data, 80)[0]
    if len(data) >= 84 + count * 50:
        facets = []
        for i in range(count):
            o = 84 + i * 50
            normal = struct.unpack_from("<fff", data, o)
            pts = [struct.unpack_from("<fff", data, o + 12 + v * 12)
                   for v in range(3)]
            facets.append((normal, pts))
        return facets
    return read_ascii_stl(data)


def read_ascii_stl(data):
    facets = []
    normal = (0.0, 0.0, 0.0)
    pts = []
    for line in data.decode("ascii", "ignore").splitlines():
        parts = line.split()
        if not parts:
            continue
        if parts[0] == "facet" and len(parts) >= 5 and parts[1] == "normal":
            normal = tuple(float(v) for v in parts[2:5])
            pts = []
        elif parts[0] == "vertex" and len(parts) >= 4:
            pts.append(tuple(float(v) for v in parts[1:4]))
        elif parts[0] == "endfacet" and len(pts) == 3:
            facets.append((normal, pts))
    return facets


def bounds(facets):
    pts = [p for _, tri in facets for p in tri]
    mins = [min(p[i] for p in pts) for i in range(3)]
    maxs = [max(p[i] for p in pts) for i in range(3)]
    centre = tuple((mins[i] + maxs[i]) / 2 for i in range(3))
    extent = max(maxs[i] - mins[i] for i in range(3)) or 1e-6
    return centre, extent


def rotate(point, yaw, tilt):
    """Same rotation the frame script uses: yaw around Y, then tilt around X."""
    x, y, z = point
    cy, sy = math.cos(yaw), math.sin(yaw)
    x, z = x * cy + z * sy, -x * sy + z * cy
    cx, sx = math.cos(tilt), math.sin(tilt)
    y, z = y * cx - z * sx, y * sx + z * cx
    return x, y, z


def normalise(v):
    length = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) or 1e-9
    return (v[0] / length, v[1] / length, v[2] / length)


def parse_color(text):
    text = text.lstrip("#")
    if len(text) != 6:
        raise ValueError("color must be RRGGBB")
    return tuple(int(text[i:i + 2], 16) for i in (0, 2, 4))


def render(facets, size, yaw, tilt, colour, ambient, diffuse, light,
           supersample, margin):
    centre, extent = bounds(facets)
    canvas = size * supersample
    scale = canvas * margin / extent
    half = canvas / 2.0
    light = normalise(light)

    image = Image.new("RGBA", (canvas, canvas), (0, 0, 0, 0))
    draw = ImageDraw.Draw(image)

    # Painter's algorithm: the camera sits on +Z looking towards -Z, so a
    # larger rotated z is nearer and has to be drawn last.
    ordered = []
    for normal, tri in facets:
        rotated = [rotate((p[0] - centre[0], p[1] - centre[1],
                           p[2] - centre[2]), yaw, tilt) for p in tri]
        depth = sum(p[2] for p in rotated) / 3.0
        ordered.append((depth, normal, rotated))
    ordered.sort(key=lambda item: item[0])

    for _, normal, rotated in ordered:
        n = rotate(normal, yaw, tilt)
        lit = ambient + diffuse * max(0.0, n[0] * light[0] + n[1] * light[1] +
                                      n[2] * light[2])
        lit = min(1.0, max(0.0, lit))
        fill = (int(colour[0] * lit), int(colour[1] * lit),
                int(colour[2] * lit), 255)
        polygon = [(half + p[0] * scale, half - p[1] * scale) for p in rotated]
        draw.polygon(polygon, fill=fill)

    return image.resize((size, size), Image.LANCZOS)


def to_rgb565a8(image):
    """RGB565 pixels (little-endian) followed by the A8 plane."""
    width, height = image.size
    pixels = list(image.getdata())
    rgb = bytearray(width * height * 2)
    alpha = bytearray(width * height)
    i = 0
    for r, g, b, a in pixels:
        value = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
        rgb[i * 2] = value & 0xFF
        rgb[i * 2 + 1] = (value >> 8) & 0xFF
        alpha[i] = a
        i += 1
    return bytes(rgb) + bytes(alpha)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("stl")
    parser.add_argument("--out-bin", required=True)
    parser.add_argument("--out-png", default=None)
    parser.add_argument("--size", type=int, default=240)
    parser.add_argument("--yaw", type=float, default=0.0,
                        help="degrees, 0 is the front view")
    parser.add_argument("--tilt", type=float, default=12.0, help="degrees")
    parser.add_argument("--color", default="ff0000")
    parser.add_argument("--ambient", type=float, default=0.45)
    parser.add_argument("--diffuse", type=float, default=0.55)
    parser.add_argument("--light", default="-0.4,0.7,0.6")
    parser.add_argument("--supersample", type=int, default=3)
    parser.add_argument("--margin", type=float, default=0.78,
                        help="model extent as a fraction of the canvas")
    args = parser.parse_args()

    facets = read_stl(args.stl)
    colour = parse_color(args.color)
    light = tuple(float(v) for v in args.light.split(","))
    image = render(facets, args.size, math.radians(args.yaw),
                   math.radians(args.tilt), colour, args.ambient,
                   args.diffuse, light, args.supersample, args.margin)

    blob = to_rgb565a8(image)
    os.makedirs(os.path.dirname(os.path.abspath(args.out_bin)), exist_ok=True)
    with open(args.out_bin, "wb") as handle:
        handle.write(blob)
    if args.out_png:
        image.save(args.out_png)

    opaque = sum(1 for _, _, _, a in image.getdata() if a > 0)
    print("triangles: %d" % len(facets))
    print("image: %dx%d RGB565A8, %d bytes (%d opaque pixels)"
          % (args.size, args.size, len(blob), opaque))
    print("wrote %s" % args.out_bin)


if __name__ == "__main__":
    main()
