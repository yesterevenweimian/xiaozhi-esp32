#!/usr/bin/env python3
"""Render a rotating STL model into the 10 astronaut animation frames.

Default style is a crisp white silhouette outline on black ("outline"), which
stays readable at 70x70. "wireframe" draws feature edges instead.

The clock animation uses 10 frames of 70x70 RGB565 (little endian, opaque
black background), 37 ms per frame.

Example:
    python scripts/stl_to_astro_frames.py model.stl --out out/model --stars
    python scripts/stl_to_astro_frames.py model.stl --out out/model --stars \
        --assets-bin main/clock/clock_assets.bin
"""

import argparse
import math
import os
import random
import re
import struct
from PIL import Image, ImageChops, ImageDraw, ImageFilter


def load_stl(path):
    data = open(path, "rb").read()
    triangles = []
    if len(data) >= 84:
        count = struct.unpack_from("<I", data, 80)[0]
        if 84 + count * 50 == len(data):
            for i in range(count):
                values = struct.unpack_from("<12f", data, 84 + i * 50)
                triangles.append((values[3:6], values[6:9], values[9:12]))
            return triangles

    vertices = []
    for line in data.decode("utf-8", "ignore").splitlines():
        parts = line.strip().split()
        if len(parts) >= 4 and parts[0].lower() == "vertex":
            vertices.append(tuple(float(v) for v in parts[1:4]))
    for i in range(0, len(vertices) - 2, 3):
        triangles.append((vertices[i], vertices[i + 1], vertices[i + 2]))
    return triangles


def rotate(point, yaw, tilt):
    x, y, z = point
    cy, sy = math.cos(yaw), math.sin(yaw)
    x, z = x * cy + z * sy, -x * sy + z * cy
    cx, sx = math.cos(tilt), math.sin(tilt)
    y, z = y * cx - z * sx, y * sx + z * cx
    return x, y, z


def bounds(triangles):
    points = [p for tri in triangles for p in tri]
    mins = [min(p[i] for p in points) for i in range(3)]
    maxs = [max(p[i] for p in points) for i in range(3)]
    center = tuple((mins[i] + maxs[i]) / 2 for i in range(3))
    extent = max(maxs[i] - mins[i] for i in range(3)) or 1e-6
    return center, extent


def project(vertex, center, yaw, tilt, scale, center_px):
    rx, ry, rz = rotate((vertex[0] - center[0], vertex[1] - center[1],
                         vertex[2] - center[2]), yaw, tilt)
    return center_px + rx * scale, center_px - ry * scale


def vector_sub(a, b):
    return a[0] - b[0], a[1] - b[1], a[2] - b[2]


def vector_cross(a, b):
    return (a[1] * b[2] - a[2] * b[1],
            a[2] * b[0] - a[0] * b[2],
            a[0] * b[1] - a[1] * b[0])


def vector_normalize(v):
    length = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
    if length < 1e-9:
        return 0.0, 0.0, 0.0
    return v[0] / length, v[1] / length, v[2] / length


def compute_edges(triangles, feature_angle_deg, max_edges=0):
    if feature_angle_deg is None:
        return [(tri[i], tri[(i + 1) % 3]) for tri in triangles for i in range(3)]

    edge_normals = {}
    for tri in triangles:
        normal = vector_normalize(vector_cross(
            vector_sub(tri[1], tri[0]), vector_sub(tri[2], tri[0])))
        for i in range(3):
            a, b = tri[i], tri[(i + 1) % 3]
            key = tuple(sorted((tuple(round(v, 4) for v in a),
                                tuple(round(v, 4) for v in b))))
            edge_normals.setdefault(key, []).append(normal)

    threshold = math.cos(math.radians(feature_angle_deg))
    edges = []
    for key, normals in edge_normals.items():
        sharp = len(normals) == 1
        for i in range(len(normals)):
            for j in range(i + 1, len(normals)):
                if sum(a * b for a, b in zip(normals[i], normals[j])) < threshold:
                    sharp = True
        if sharp:
            edges.append((key[0], key[1]))
    if max_edges > 0 and len(edges) > max_edges:
        def length(edge):
            a, b = edge
            return (a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2 + (a[2] - b[2]) ** 2
        edges.sort(key=length, reverse=True)
        edges = edges[:max_edges]
    return edges


def parse_color(text):
    text = text.lstrip("#")
    if len(text) != 6:
        raise ValueError("color must be RRGGBB")
    return tuple(int(text[i:i + 2], 16) for i in (0, 2, 4))


def render_outline(triangles, size, frame_count, tilt, stars, supersample, threshold,
                   axis, color, oscillation_deg, mode, outline_color):
    center, extent = bounds(triangles)
    canvas_size = size * supersample
    scale = canvas_size * 0.72 / extent
    center_px = canvas_size / 2
    rng = random.Random(20261211)
    star_color = tuple(int(c * 0.35) for c in color)
    star_points = [(rng.randrange(size), rng.randrange(size))
                   for _ in range(12)] if stars else []

    base_mask = None
    if axis == "z":
        base_mask = Image.new("L", (canvas_size, canvas_size), 0)
        draw = ImageDraw.Draw(base_mask)
        for tri in triangles:
            draw.polygon([project(v, center, 0, 0, scale, center_px) for v in tri],
                         fill=255)

    frames = []
    for frame in range(frame_count):
        if axis == "z":
            angle = -360.0 * frame / frame_count
            mask = base_mask.rotate(angle, resample=Image.BICUBIC,
                                    center=(center_px, center_px))
        else:
            if axis == "y-osc":
                amplitude = math.radians(oscillation_deg)
                half = frame_count / 2
                step = 2 * amplitude / half if half > 0 else 0
                if frame <= half:
                    yaw = -amplitude + step * frame
                else:
                    yaw = amplitude - step * (frame - half)
            else:
                yaw = 2 * math.pi * frame / frame_count
            mask = Image.new("L", (canvas_size, canvas_size), 0)
            draw = ImageDraw.Draw(mask)
            for tri in triangles:
                draw.polygon(
                    [project(v, center, yaw, tilt, scale, center_px) for v in tri],
                    fill=255)

        if mode in ("solid", "hybrid"):
            shape = mask.resize((size, size), Image.LANCZOS)
            shape = shape.point(lambda v: 255 if v > threshold else 0)
        else:
            shape = mask.filter(ImageFilter.FIND_EDGES)
            shape = shape.resize((size, size), Image.LANCZOS)
            shape = shape.point(lambda v: 255 if v > threshold else 0)

        image = Image.new("RGB", (size, size), (0, 0, 0))
        for sx, sy in star_points:
            if shape.getpixel((sx, sy)) == 0:
                image.putpixel((sx, sy), star_color)
        image.paste(color, (0, 0), shape)
        if mode == "hybrid":
            border = ImageChops.subtract(shape, shape.filter(ImageFilter.MinFilter(3)))
            image.paste(outline_color, (0, 0), border)
        frames.append(image)
    return frames


def render_wireframe(triangles, edges, size, frame_count, tilt, stars, supersample,
                     dots, color, axis, oscillation_deg, line_width):
    points = [p for edge in edges for p in edge]
    mins = [min(p[i] for p in points) for i in range(3)]
    maxs = [max(p[i] for p in points) for i in range(3)]
    center = tuple((mins[i] + maxs[i]) / 2 for i in range(3))
    extent = max(maxs[i] - mins[i] for i in range(3)) or 1e-6
    canvas_size = size * supersample
    scale = canvas_size * 0.72 / extent
    center_px = canvas_size / 2
    stroke = max(1, int(round(line_width * supersample)))
    rng = random.Random(20261211)
    star_color = tuple(int(c * 0.35) for c in color)
    star_points = [(rng.randrange(canvas_size), rng.randrange(canvas_size),
                    star_color) for _ in range(12)] if stars else []

    frames = []
    for frame in range(frame_count):
        if axis == "y-osc":
            amplitude = math.radians(oscillation_deg)
            half = frame_count / 2
            step = 2 * amplitude / half if half > 0 else 0
            if frame <= half:
                yaw = -amplitude + step * frame
            else:
                yaw = amplitude - step * (frame - half)
        else:
            yaw = 2 * math.pi * frame / frame_count
        image = Image.new("RGB", (canvas_size, canvas_size), (0, 0, 0))
        draw = ImageDraw.Draw(image)
        for sx, sy, sc in star_points:
            draw.point((sx, sy), fill=sc)

        for a, b in edges:
            pa = project(a, center, yaw, tilt, scale, center_px)
            pb = project(b, center, yaw, tilt, scale, center_px)
            draw.line([pa, pb], fill=color,
                      width=stroke)
            if dots:
                radius = max(1, supersample // 2)
                for px, py in (pa, pb):
                    draw.ellipse([px - radius, py - radius,
                                  px + radius, py + radius], fill=color)
        frames.append(image.resize((size, size), Image.LANCZOS))
    return frames


def frames_to_rgb565(frames):
    data = bytearray()
    for frame in frames:
        pixels = frame.load()
        for y in range(frame.height):
            for x in range(frame.width):
                r, g, b = pixels[x, y]
                data += struct.pack("<H", ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3))
    return bytes(data)


def replace_astronaut_frames(assets_bin, assets_cc, rgb565):
    text = open(assets_cc, encoding="utf-8").read()
    entries = re.findall(r'\{"ASTRO_(\d+)",\s*70,\s*70,\s*(\d+),\s*(\d+)\}', text)
    if len(entries) != 10:
        raise RuntimeError("Expected 10 ASTRO entries in %s" % assets_cc)
    frame_size = 70 * 70 * 2
    if len(rgb565) != frame_size * 10:
        raise RuntimeError("Unexpected frame data size")

    backup = assets_bin + ".bak"
    if not os.path.exists(backup):
        open(backup, "wb").write(open(assets_bin, "rb").read())
    with open(assets_bin, "r+b") as f:
        for index, offset, size in sorted(entries, key=lambda entry: int(entry[0])):
            if int(size) != frame_size:
                raise RuntimeError("ASTRO frame size mismatch")
            f.seek(int(offset))
            f.write(rgb565[int(index) * frame_size:(int(index) + 1) * frame_size])


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("stl")
    parser.add_argument("--out", default="astro_frames")
    parser.add_argument("--size", type=int, default=70)
    parser.add_argument("--frames", type=int, default=10)
    parser.add_argument("--tilt", type=float, default=12.0)
    parser.add_argument("--axis", choices=["y", "z", "y-osc"], default="y",
                        help="y: full turntable; y-osc: +-N degree oscillation; z: screen-normal spin")
    parser.add_argument("--oscillation-deg", type=float, default=40.0)
    parser.add_argument("--color", default="ffffff", help="fill/line color RRGGBB")
    parser.add_argument("--outline-color", default="ffffff",
                        help="hybrid outline color RRGGBB")
    parser.add_argument("--stars", action="store_true")
    parser.add_argument("--supersample", type=int, default=4)
    parser.add_argument("--style", choices=["outline", "solid", "hybrid", "wireframe"],
                        default="outline")
    parser.add_argument("--gif-duration", type=int, default=100)
    parser.add_argument("--threshold", type=int, default=25)
    parser.add_argument("--feature-angle", type=float, default=25.0)
    parser.add_argument("--max-edges", type=int, default=0,
                        help="keep only the N longest feature edges (0 = all)")
    parser.add_argument("--line-width", type=float, default=1.0,
                        help="wireframe line width in output pixels")
    parser.add_argument("--all-edges", action="store_true")
    parser.add_argument("--dots", action="store_true")
    parser.add_argument("--assets-bin")
    parser.add_argument("--assets-cc")
    args = parser.parse_args()

    os.makedirs(args.out, exist_ok=True)
    triangles = load_stl(args.stl)
    if not triangles:
        raise SystemExit("No triangles found in %s" % args.stl)
    print("Triangles:", len(triangles))

    if args.style in ("outline", "solid", "hybrid"):
        frames = render_outline(triangles, args.size, args.frames,
                                math.radians(args.tilt), args.stars,
                                args.supersample, args.threshold,
                                args.axis, parse_color(args.color),
                                args.oscillation_deg, args.style,
                                parse_color(args.outline_color))
    else:
        feature_angle = None if args.all_edges else args.feature_angle
        edges = compute_edges(triangles, feature_angle, args.max_edges)
        print("Edges:", len(edges))
        frames = render_wireframe(triangles, edges, args.size, args.frames,
                                  math.radians(args.tilt), args.stars,
                                  args.supersample, args.dots,
                                  parse_color(args.color), args.axis,
                                  args.oscillation_deg, args.line_width)

    for i, frame in enumerate(frames):
        frame.save(os.path.join(args.out, "astro_%d.png" % i))
    preview = [frame.resize((args.size * 4, args.size * 4), Image.NEAREST)
               for frame in frames]
    preview[0].save(os.path.join(args.out, "preview.gif"), save_all=True,
                    append_images=preview[1:], duration=args.gif_duration,
                    loop=0, disposal=2)

    rgb565 = frames_to_rgb565(frames)
    open(os.path.join(args.out, "astro_frames.bin"), "wb").write(rgb565)
    if args.assets_bin:
        assets_cc = args.assets_cc or os.path.join(
            os.path.dirname(args.assets_bin), "clock_assets.cc")
        replace_astronaut_frames(args.assets_bin, assets_cc, rgb565)
        print("Updated", args.assets_bin)
    print("Wrote", len(frames), "frames to", args.out)


if __name__ == "__main__":
    main()
