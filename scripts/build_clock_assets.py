"""Build or patch main/clock/clock_assets.bin (RGB565 little-endian blob).

The blob is a plain concatenation of the images listed below, in this exact
order, with no header and no padding.  clock_assets.cc stores the matching
offset/size table, and main/CMakeLists.txt embeds the blob with EMBED_FILES.

Usage:

    # dump the current blob into editable PNGs
    python scripts/build_clock_assets.py --extract out/clock_png

    # rebuild blob + offset table from a directory of PNGs/JPGs
    python scripts/build_clock_assets.py --images out/clock_png \
        --out-bin main/clock/clock_assets.bin \
        --out-cc main/clock/clock_assets.cc

    # check that a rebuilt blob is byte-identical to the current one
    python scripts/build_clock_assets.py --images out/clock_png \
        --out-bin out/clock_assets.bin --check main/clock/clock_assets.bin

Every image file is looked up as <dir>/<NAME>.png (or .jpg/.jpeg/.webp) and is
resized to the fixed size of that slot if needed.  The astronaut frames
(ASTRO_0..9) can also be replaced in place without touching the table:

    python scripts/stl_to_astro_frames.py model.stl --assets-bin main/clock/clock_assets.bin
"""

import argparse
import hashlib
import os
import re
import struct

from PIL import Image

# Astronaut animation edge length in pixels (each frame is square).
ASTRO_SIZE = 90


def asset_list(astro_size=ASTRO_SIZE):
    """(name, width, height) in ClockImage enum order."""
    assets = []
    for i in range(10):
        assets.append(("W36_%d" % i, 36, 60))
    for i in range(10):
        assets.append(("O36_%d" % i, 36, 60))
    for i in range(10):
        assets.append(("W18_%d" % i, 18, 30))
    for code in (0, 1, 2, 3, 4, 5, 6, 7, 9, 11, 13, 14, 15, 16, 18, 19, 20,
                 29, 30, 31, 53, 99):
        assets.append(("WX_T%d" % code, 60, 60))
    for i in range(10):
        assets.append(("ASTRO_%d" % i, astro_size, astro_size))
    assets.append(("TEMP_ICON", 24, 24))
    assets.append(("HUM_ICON", 24, 24))
    return assets


ASSETS = asset_list()

CC_TEMPLATE = """#include "clock_assets.h"

#include <cstring>

extern const uint8_t clock_assets_bin_start[] asm("_binary_clock_assets_bin_start");

namespace {{

struct ImageMeta {{
    const char* name;
    uint16_t width;
    uint16_t height;
    uint32_t offset;
    uint32_t size;
}};

constexpr ImageMeta kImages[] = {{
{table}}};

lv_image_dsc_t g_images[static_cast<int>(ClockImage::COUNT)];
bool g_initialized = false;

void InitImages() {{
    if (g_initialized) return;
    g_initialized = true;
    for (size_t i = 0; i < sizeof(kImages) / sizeof(kImages[0]); ++i) {{
        lv_image_dsc_t& dsc = g_images[i];
        std::memset(&dsc, 0, sizeof(dsc));
        dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
        dsc.header.cf = LV_COLOR_FORMAT_RGB565;
        dsc.header.w = kImages[i].width;
        dsc.header.h = kImages[i].height;
        dsc.header.stride = kImages[i].width * 2;
        dsc.data_size = kImages[i].size;
        dsc.data = clock_assets_bin_start + kImages[i].offset;
    }}
}}

}}  // namespace

const lv_image_dsc_t* ClockImageGet(ClockImage image) {{
    int index = static_cast<int>(image);
    if (index < 0 || index >= static_cast<int>(ClockImage::COUNT)) return nullptr;
    InitImages();
    return &g_images[index];
}}

const char* ClockImageName(ClockImage image) {{
    int index = static_cast<int>(image);
    if (index < 0 || index >= static_cast<int>(ClockImage::COUNT)) return "";
    return kImages[index].name;
}}
"""


def encode_rgb565(image):
    """RGB565 little-endian, same packing as stl_to_astro_frames.py."""
    image = image.convert("RGB")
    data = bytearray()
    pixels = image.load()
    for y in range(image.height):
        for x in range(image.width):
            r, g, b = pixels[x, y]
            data += struct.pack("<H", ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3))
    return bytes(data)


def decode_rgb565(raw, width, height):
    image = Image.new("RGB", (width, height))
    pixels = image.load()
    for y in range(height):
        for x in range(width):
            value = struct.unpack_from("<H", raw, (y * width + x) * 2)[0]
            pixels[x, y] = ((value >> 11) << 3, ((value >> 5) & 0x3F) << 2,
                            (value & 0x1F) << 3)
    return image


def find_image(directory, name):
    for ext in (".png", ".jpg", ".jpeg", ".webp", ".bmp"):
        path = os.path.join(directory, name + ext)
        if os.path.isfile(path):
            return path
    return None


def extract(bin_path, out_dir, cc_path=None):
    os.makedirs(out_dir, exist_ok=True)
    raw = open(bin_path, "rb").read()
    if cc_path:
        entries = parse_cc(cc_path)
    else:
        entries = [(name, width, height, offset, width * height * 2)
                   for offset, (name, width, height)
                   in enumerate_assets(ASSETS)]
    for name, width, height, offset, size in entries:
        if offset + size > len(raw):
            raise SystemExit("blob too short at %s" % name)
        decode_rgb565(raw[offset:offset + size], width, height).save(
            os.path.join(out_dir, name + ".png"))
    end = max(offset + size for _, _, _, offset, size in entries)
    if end != len(raw):
        print("warning: %d trailing bytes ignored" % (len(raw) - end))
    print("Extracted %d images to %s" % (len(entries), out_dir))


def enumerate_assets(assets):
    offset = 0
    for name, width, height in assets:
        yield offset, (name, width, height)
        offset += width * height * 2


def build(images_dir, out_bin, out_cc, astro_size=ASTRO_SIZE):
    blob = bytearray()
    table_lines = []
    for name, width, height in asset_list(astro_size):
        path = find_image(images_dir, name)
        if path is None:
            raise SystemExit("missing image for %s in %s" % (name, images_dir))
        image = Image.open(path)
        if image.size != (width, height):
            image = image.resize((width, height), Image.LANCZOS)
        data = encode_rgb565(image)
        size = len(data)
        table_lines.append('    {"%s", %d, %d, %d, %d},\n'
                           % (name, width, height, len(blob), size))
        blob += data

    os.makedirs(os.path.dirname(os.path.abspath(out_bin)), exist_ok=True)
    open(out_bin, "wb").write(bytes(blob))
    print("Wrote %s (%d bytes)" % (out_bin, len(blob)))

    if out_cc:
        text = CC_TEMPLATE.format(table="".join(table_lines))
        os.makedirs(os.path.dirname(os.path.abspath(out_cc)), exist_ok=True)
        open(out_cc, "w", encoding="utf-8", newline="\n").write(text)
        print("Wrote %s" % out_cc)
    return bytes(blob)


TABLE_RE = re.compile(r'\{"([^"]+)",\s*(\d+),\s*(\d+),\s*(\d+),\s*(\d+)\}')


def parse_cc(cc_path):
    """Read the kImages offset table out of clock_assets.cc."""
    text = open(cc_path, encoding="utf-8").read()
    entries = [(name, int(w), int(h), int(offset), int(size))
               for name, w, h, offset, size in TABLE_RE.findall(text)]
    if not entries:
        raise SystemExit("no kImages table found in %s" % cc_path)
    return entries


def build_from_cc(cc_path, images_dir, out_bin):
    """Pack images into the slots described by clock_assets.cc.

    clock_assets.cc carries layout metadata only (name/width/height/offset/
    size); the pixels come from images_dir/<NAME>.png.  Offsets are honoured
    exactly, so the resulting blob matches the table byte for byte.
    """
    entries = parse_cc(cc_path)
    total = max(offset + size for _, _, _, offset, size in entries)
    blob = bytearray(total)
    cursor = 0
    for name, width, height, offset, size in entries:
        expected = width * height * 2
        if size != expected:
            raise SystemExit("%s: size %d != %dx%d*2 (%d)"
                             % (name, size, width, height, expected))
        if offset < cursor:
            raise SystemExit("%s: offset %d overlaps previous image"
                             % (name, offset))
        if offset > cursor:
            print("warning: %d byte gap before %s (filled with 0)"
                  % (offset - cursor, name))
        path = find_image(images_dir, name)
        if path is None:
            raise SystemExit("missing image for %s in %s" % (name, images_dir))
        image = Image.open(path)
        if image.size != (width, height):
            image = image.resize((width, height), Image.LANCZOS)
        blob[offset:offset + size] = encode_rgb565(image)
        cursor = offset + size

    os.makedirs(os.path.dirname(os.path.abspath(out_bin)), exist_ok=True)
    open(out_bin, "wb").write(bytes(blob))
    print("Wrote %s (%d bytes, %d images from %s)"
          % (out_bin, len(blob), len(entries), cc_path))
    return bytes(blob)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--bin", default="main/clock/clock_assets.bin",
                        help="blob to read (used by --extract)")
    parser.add_argument("--extract", metavar="DIR",
                        help="dump the blob into DIR as editable PNGs")
    parser.add_argument("--images", metavar="DIR",
                        help="rebuild the blob from DIR/<NAME>.png")
    parser.add_argument("--cc", metavar="CC",
                        help="use the kImages table in this clock_assets.cc "
                             "as the layout manifest")
    parser.add_argument("--out-bin", default="main/clock/clock_assets.bin")
    parser.add_argument("--out-cc", default=None,
                        help="regenerate the offset table in this .cc file")
    parser.add_argument("--check", metavar="BIN",
                        help="compare the rebuilt blob with BIN")
    parser.add_argument("--astro-size", type=int, default=ASTRO_SIZE,
                        help="astronaut frame edge length in pixels "
                             "(default %d)" % ASTRO_SIZE)
    parser.add_argument("--list", action="store_true",
                        help="print the asset order and sizes")
    args = parser.parse_args()

    if args.list:
        offset = 0
        assets = asset_list(args.astro_size)
        for name, width, height in assets:
            size = width * height * 2
            print("%-10s %3dx%-3d offset=%7d size=%6d" % (name, width, height,
                                                          offset, size))
            offset += size
        print("total=%d bytes, %d images" % (offset, len(assets)))
        return

    if args.extract:
        extract(args.bin, args.extract, args.cc)
        return

    if not args.images:
        parser.error("one of --extract, --images or --list is required")

    if args.cc:
        blob = build_from_cc(args.cc, args.images, args.out_bin)
    else:
        blob = build(args.images, args.out_bin, args.out_cc, args.astro_size)

    if args.check:
        reference = open(args.check, "rb").read()
        if reference == blob:
            print("OK: rebuilt blob matches %s" % args.check)
        else:
            print("MISMATCH: %s (%d bytes) vs rebuilt (%d bytes)"
                  % (args.check, len(reference), len(blob)))
            print("  sha256 reference: %s" % hashlib.sha256(reference).hexdigest())
            print("  sha256 rebuilt  : %s" % hashlib.sha256(blob).hexdigest())
            raise SystemExit(1)


if __name__ == "__main__":
    main()
