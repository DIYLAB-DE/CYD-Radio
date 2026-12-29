#!/usr/bin/env python3
"""Generates fonts.c and fonts.h: text in fixed sizes, the digits of the clock and the icons as bitmaps with 4 bits per pixel.

  tools/mkfont.py                 write to main/
  tools/mkfont.py --out DIR       write to another folder
  tools/mkfont.py --font FILE     use another font file

The text comes from Adwaita Sans (Fedora: adwaita-sans-fonts), a variant of Inter under the SIL OFL 1.1. The icons come from icons.py. FreeType and HarfBuzz of the system are called directly, no further Python packages are needed.
"""
import argparse
import ctypes as ct
import math
import os
import re
import sys

from icons import FILL, KEY_ICONS, KEY_SIZE, STATUS_ICONS, STATUS_SIZE

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONT_FILE = "/usr/share/fonts/adwaita-sans-fonts/AdwaitaSans-Regular.ttf"

REGULAR, SEMIBOLD = 400, 600
CLOCK = "font_clock"

LATIN = "".join(chr(c) for c in (*range(0x20, 0x7F), *range(0xA1, 0x100))) + "ŒœŠšŸŽž‘’‚“”„•€\u2013\u2014\u2026"  # at the end the two dashes and "..."
CYRILLIC = "".join(chr(c) for c in (*range(0x0400, 0x0460), 0x0490, 0x0491))
TEXT_CHARS = LATIN + CYRILLIC
# Name, size in pixels, weight, characters, description
FONTS = [
    ("font_12", 12, REGULAR, TEXT_CHARS, "numbers, date, data rate and notes"),
    ("font_15", 15, REGULAR, TEXT_CHARS, "title of the piece and explanations"),
    ("font_16", 16, REGULAR, TEXT_CHARS, "rows of a list and keys"),
    ("font_16b", 16, SEMIBOLD, TEXT_CHARS, "selected row of a list"),
    ("font_17b", 17, SEMIBOLD, TEXT_CHARS, "performer and heading of the station list"),
    ("font_19b", 19, SEMIBOLD, TEXT_CHARS, "yellow header"),
    (CLOCK, 54, SEMIBOLD, "0123456789:-", "clock, only digits, colon and hyphen"),
]
KERN_CHARS = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.,:;-'\"/()ÄÖÜäöüßéèáà"
KERN_SIZE = 17       # the distances of this size apply to all sizes
KERN_UNIT = 256      # kerning is stored in fractions of the font size
KERN_MIN = 6         # smaller values stay below half a pixel in every size
ADVANCE_UNIT = 64    # advance widths are stored in fractions of a pixel
ICON_BASE = 0xE000   # first code point of the icons, private use area
LEVELS = 15          # highest opacity
SAMPLES = 16         # samples per pixel and axis for the icons


# ===================================================================
# FreeType and HarfBuzz
# ===================================================================

class Vector(ct.Structure):
    _fields_ = [("x", ct.c_long), ("y", ct.c_long)]


class Generic(ct.Structure):
    _fields_ = [("data", ct.c_void_p), ("finalizer", ct.c_void_p)]


class Bitmap(ct.Structure):
    _fields_ = [("rows", ct.c_uint), ("width", ct.c_uint), ("pitch", ct.c_int), ("buffer", ct.POINTER(ct.c_ubyte)), ("num_grays", ct.c_ushort), ("pixel_mode", ct.c_ubyte), ("palette_mode", ct.c_ubyte), ("palette", ct.c_void_p)]


class GlyphSlot(ct.Structure):
    _fields_ = [("library", ct.c_void_p), ("face", ct.c_void_p), ("next", ct.c_void_p), ("glyph_index", ct.c_uint), ("generic", Generic), ("metrics", ct.c_long * 8), ("linear_hori_advance", ct.c_long), ("linear_vert_advance", ct.c_long), ("advance", Vector), ("format", ct.c_int), ("bitmap", Bitmap), ("bitmap_left", ct.c_int), ("bitmap_top", ct.c_int)]


class Face(ct.Structure):
    _fields_ = [("num_faces", ct.c_long), ("face_index", ct.c_long), ("face_flags", ct.c_long), ("style_flags", ct.c_long), ("num_glyphs", ct.c_long), ("family_name", ct.c_char_p), ("style_name", ct.c_char_p), ("num_fixed_sizes", ct.c_int), ("available_sizes", ct.c_void_p), ("num_charmaps", ct.c_int), ("charmaps", ct.c_void_p), ("generic", Generic), ("bbox", ct.c_long * 4), ("units_per_em", ct.c_ushort), ("ascender", ct.c_short), ("descender", ct.c_short), ("height", ct.c_short), ("max_advance_width", ct.c_short), ("max_advance_height", ct.c_short), ("underline_position", ct.c_short), ("underline_thickness", ct.c_short), ("glyph", ct.POINTER(GlyphSlot))]


class Variation(ct.Structure):
    _fields_ = [("tag", ct.c_uint32), ("value", ct.c_float)]


class GlyphInfo(ct.Structure):
    _fields_ = [("codepoint", ct.c_uint32), ("mask", ct.c_uint32), ("cluster", ct.c_uint32), ("var1", ct.c_uint32), ("var2", ct.c_uint32)]


class GlyphPosition(ct.Structure):
    _fields_ = [("x_advance", ct.c_int32), ("y_advance", ct.c_int32), ("x_offset", ct.c_int32), ("y_offset", ct.c_int32), ("var", ct.c_uint32)]


LOAD_NO_BITMAP = 0x8
LOAD_FORCE_AUTOHINT = 0x20
LOAD_TARGET_LIGHT = 1 << 16
OPTICAL_MIN, OPTICAL_MAX = 14, 32  # range of the optical size in the font file, larger sizes are drawn finer and set closer


def tag(s):
    return int.from_bytes(s.encode(), "big")


class Font:
    """One size and weight of the font file, with outlines from FreeType and spacing from HarfBuzz."""

    def __init__(self, path, size, weight):
        self.size = size
        optical = min(OPTICAL_MAX, max(OPTICAL_MIN, size))
        self.ft = ct.CDLL("libfreetype.so.6")
        self.hb = ct.CDLL("libharfbuzz.so.0")
        self.ft.FT_Set_Transform.argtypes = [ct.c_void_p, ct.c_void_p, ct.POINTER(Vector)]
        lib = ct.c_void_p()
        self.check(self.ft.FT_Init_FreeType(ct.byref(lib)))
        self.face = ct.POINTER(Face)()
        self.check(self.ft.FT_New_Face(lib, path.encode(), ct.c_long(0), ct.byref(self.face)))
        axes = (ct.c_long * 2)(optical << 16, weight << 16)  # the file has the axes opsz and wght in this order
        self.check(self.ft.FT_Set_Var_Design_Coordinates(self.face, 2, axes))

        for name in ("hb_blob_create_from_file", "hb_face_create", "hb_font_create", "hb_buffer_create", "hb_buffer_get_glyph_infos", "hb_buffer_get_glyph_positions"):
            getattr(self.hb, name).restype = ct.c_void_p
        blob = ct.c_void_p(self.hb.hb_blob_create_from_file(path.encode()))
        self.hb_font = ct.c_void_p(self.hb.hb_font_create(ct.c_void_p(self.hb.hb_face_create(blob, 0))))
        self.em = self.face.contents.units_per_em
        self.hb.hb_font_set_scale(self.hb_font, self.em, self.em)
        self.hb.hb_font_set_variations(self.hb_font, (Variation * 2)(Variation(tag("opsz"), optical), Variation(tag("wght"), weight)), 2)

    @staticmethod
    def check(error):
        if error:
            sys.exit(f"FreeType meldet Fehler {error}. Ist die Schriftdatei vorhanden?")

    def shape(self, text):
        """Returns [(glyph index, advance in font units), ...] with kerning and contextual forms."""
        buf = ct.c_void_p(self.hb.hb_buffer_create())
        data = text.encode()
        self.hb.hb_buffer_add_utf8(buf, data, len(data), 0, len(data))
        self.hb.hb_buffer_guess_segment_properties(buf)
        self.hb.hb_shape(self.hb_font, buf, None, 0)
        n = ct.c_uint()
        infos = ct.cast(self.hb.hb_buffer_get_glyph_infos(buf, ct.byref(n)), ct.POINTER(GlyphInfo))
        places = ct.cast(self.hb.hb_buffer_get_glyph_positions(buf, ct.byref(n)), ct.POINTER(GlyphPosition))
        out = [(infos[i].codepoint, places[i].x_advance) for i in range(n.value)]
        self.hb.hb_buffer_destroy(buf)
        return out

    def width(self, text):
        """Returns the width of a text in pixels."""
        return sum(a for _, a in self.shape(text)) * self.size / self.em

    def render(self, index):
        """Returns (left, top above the baseline, rows of opacities 0 to 15) of a glyph."""
        self.check(self.ft.FT_Set_Char_Size(self.face, ct.c_long(0), ct.c_long(self.size * 64), 72, 72))
        self.check(self.ft.FT_Load_Glyph(self.face, index, ct.c_int32(LOAD_NO_BITMAP | LOAD_FORCE_AUTOHINT | LOAD_TARGET_LIGHT)))
        slot = self.face.contents.glyph
        self.check(self.ft.FT_Render_Glyph(slot, 0))
        s = slot.contents
        b = s.bitmap
        rows = [[(b.buffer[y * b.pitch + x] * LEVELS + 127) // 255 for x in range(b.width)] for y in range(b.rows)]
        return s.bitmap_left, s.bitmap_top, rows


# ===================================================================
# Icons
# ===================================================================

ARC_STEPS = 24    # straight pieces per half turn
CURVE_STEPS = 16  # straight pieces per curve


def arc_points(x0, y0, r, big, sweep, x1, y1):
    """Returns points on an SVG arc with the radii r, without the first one."""
    rx, ry = r
    dx, dy = (x0 - x1) / 2, (y0 - y1) / 2
    scale = max(1.0, math.sqrt((dx / rx) ** 2 + (dy / ry) ** 2))
    rx, ry = rx * scale, ry * scale
    d = (dx / rx) ** 2 + (dy / ry) ** 2
    f = math.sqrt(max(0.0, 1 / d - 1)) * (-1 if big == sweep else 1)
    cx, cy = f * rx * dy / ry + (x0 + x1) / 2, -f * ry * dx / rx + (y0 + y1) / 2
    a0, a1 = math.atan2((y0 - cy) / ry, (x0 - cx) / rx), math.atan2((y1 - cy) / ry, (x1 - cx) / rx)
    if sweep and a1 <= a0:
        a1 += 2 * math.pi
    if not sweep and a1 >= a0:
        a1 -= 2 * math.pi
    n = max(2, math.ceil(abs(a1 - a0) / math.pi * ARC_STEPS))
    return [(cx + rx * math.cos(a0 + (a1 - a0) * i / n), cy + ry * math.sin(a0 + (a1 - a0) * i / n)) for i in range(1, n + 1)]


def flatten(path):
    """Converts an SVG path into a list of (points, closed)."""
    tokens = re.findall(r"[A-Za-z]|-?(?:\d+\.?\d*|\.\d+)", path)
    parts, x, y, i, cmd = [], 0.0, 0.0, 0, ""

    def number():
        nonlocal i
        i += 1
        return float(tokens[i - 1])

    while i < len(tokens):
        if tokens[i].isalpha():
            cmd = tokens[i]
            i += 1
        rel, kind = cmd.islower(), cmd.upper()
        bx, by = (x, y) if rel else (0.0, 0.0)
        if kind == "Z":
            points = parts[-1][0]
            parts[-1] = (points, True)
            x, y = points[0]
            parts.append(([(x, y)], False))
            continue
        if kind == "M":
            x, y = bx + number(), by + number()
            parts.append(([(x, y)], False))
            cmd = "l" if rel else "L"
            continue
        points = parts[-1][0]
        if kind == "L":
            x, y = bx + number(), by + number()
            points.append((x, y))
        elif kind == "H":
            x = bx + number()
            points.append((x, y))
        elif kind == "V":
            y = by + number()
            points.append((x, y))
        elif kind == "Q":
            qx, qy = bx + number(), by + number()
            ex, ey = bx + number(), by + number()
            for k in range(1, CURVE_STEPS + 1):
                t = k / CURVE_STEPS
                points.append(((1 - t) ** 2 * x + 2 * t * (1 - t) * qx + t * t * ex, (1 - t) ** 2 * y + 2 * t * (1 - t) * qy + t * t * ey))
            x, y = ex, ey
        elif kind == "A":
            r = number(), number()
            number()  # rotation of the ellipse, always 0
            big, sweep = number() != 0, number() != 0
            ex, ey = bx + number(), by + number()
            points += arc_points(x, y, r, big, sweep, ex, ey)
            x, y = ex, ey
        else:
            sys.exit(f"Unbekannter Pfadbefehl {cmd}")
    return [p for p in parts if len(p[0]) > 1]


def near(px, py, a, b, r2):
    """Returns whether a point is closer to the line from a to b than the root of r2."""
    dx, dy = b[0] - a[0], b[1] - a[1]
    d = dx * dx + dy * dy
    t = max(0.0, min(1.0, ((px - a[0]) * dx + (py - a[1]) * dy) / d)) if d else 0.0
    return (px - a[0] - t * dx) ** 2 + (py - a[1] - t * dy) ** 2 <= r2


def winding(px, py, parts):
    n = 0
    for points, _ in parts:
        for a, b in zip(points, points[1:] + points[:1]):
            if (a[1] <= py) != (b[1] <= py) and a[0] + (py - a[1]) * (b[0] - a[0]) / (b[1] - a[1]) > px:
                n += 1 if b[1] > a[1] else -1
    return n


def draw_icon(shapes, origin, w, h):
    """Returns the rows of an icon with opacities from 0 to 15."""
    hits = [[0] * (w * SAMPLES) for _ in range(h * SAMPLES)]
    for path, width in shapes:
        parts = [([(x - origin[0], y - origin[1]) for x, y in points], closed) for points, closed in flatten(path)]
        r2 = (width / 2) ** 2
        for points, closed in parts if width != FILL else [([p for q in parts for p in q[0]], False)]:
            lines = list(zip(points, points[1:])) + ([(points[-1], points[0])] if closed else [])
            for a, b in lines if width != FILL else [(points[0], points[0])]:
                box = points if width == FILL else (a, b)
                x0, x1 = min(p[0] for p in box) - width, max(p[0] for p in box) + width
                y0, y1 = min(p[1] for p in box) - width, max(p[1] for p in box) + width
                for sy in range(max(0, int(y0 * SAMPLES)), min(h * SAMPLES, int(y1 * SAMPLES) + 1)):
                    for sx in range(max(0, int(x0 * SAMPLES)), min(w * SAMPLES, int(x1 * SAMPLES) + 1)):
                        px, py = (sx + 0.5) / SAMPLES, (sy + 0.5) / SAMPLES
                        if not hits[sy][sx] and (winding(px, py, parts) if width == FILL else near(px, py, a, b, r2)):
                            hits[sy][sx] = 1
    full = SAMPLES * SAMPLES
    return [[(sum(sum(hits[y * SAMPLES + k][x * SAMPLES:(x + 1) * SAMPLES]) for k in range(SAMPLES)) * LEVELS + full // 2) // full for x in range(w)] for y in range(h)]


# ===================================================================
# Output
# ===================================================================

def trim(left, top, rows):
    """Removes transparent edges, returns the new left and top edge and the remaining rows."""
    while rows and not any(rows[0]):
        rows, top = rows[1:], top + 1
    while rows and not any(rows[-1]):
        rows = rows[:-1]
    while rows and rows[0] and not any(r[0] for r in rows):
        rows, left = [r[1:] for r in rows], left + 1
    while rows and rows[0] and not any(r[-1] for r in rows):
        rows = [r[:-1] for r in rows]
    return left, top, rows


def pack(rows):
    """Packs opacities into bytes, upper half first."""
    flat = [v for r in rows for v in r]
    flat += [0] * (len(flat) % 2)
    return [flat[i] << 4 | flat[i + 1] for i in range(0, len(flat), 2)]


class FontData:
    """Bitmaps and measures of a font as they are written to fonts.c."""

    def __init__(self, name, size, height, ascent, note):
        self.name, self.size, self.height, self.ascent, self.note = name, size, height, ascent, note
        self.glyphs, self.data, self.kerns = [], [], []

    def add(self, cp, left, top, rows, advance):
        left, top, rows = trim(left, top, rows)
        w, h = (len(rows[0]), len(rows)) if rows else (0, 0)
        self.glyphs.append((cp, w, h, left if w else 0, top if w else 0, round(advance * ADVANCE_UNIT), len(self.data)))
        self.data += pack(rows)

    def write(self, f, kern_table):
        f.write(f"\nstatic const uint8_t {self.name}_data[] = {{\n")
        for i in range(0, len(self.data), 32):
            f.write("    " + ",".join(map(str, self.data[i:i + 32])) + ",\n")
        f.write(f"}};\n\nstatic const glyph_t {self.name}_glyphs[] = {{\n")
        for g in sorted(self.glyphs):
            f.write(f"    {{ 0x{g[0]:04X}, {', '.join(map(str, g[1:]))} }},\n")
        f.write(f"}};\n\nconst font_t {self.name} = {{ {self.size}, {self.height}, {self.ascent}, {len(self.glyphs)}, {self.name}_glyphs, {self.name}_data, {kern_table or 'NULL'}, {len(self.kerns)} }};\n")

    def bytes(self):
        return len(self.data) + 12 * len(self.glyphs)


def single(font, name, c):
    """Returns (glyph index, advance in font units) of a character. Between digits, the font raises the colon to the middle of their height."""
    return font.shape("0:0")[1] if name == CLOCK and c == ":" else font.shape(c)[0]


def text_font(font, name, chars, note):
    face, size = font.face.contents, font.size
    ascent = round(face.ascender * size / font.em)
    out = FontData(name, size, ascent + round(-face.descender * size / font.em), ascent, note)
    for c in chars:
        index, advance = single(font, name, c)
        left, top, rows = font.render(index)
        out.add(ord(c), left, ascent - top, rows, advance * size / font.em)
    return out


def kerning(font, name, chars):
    """Returns [(first, second, distance), ...] for all pairs that need one."""
    advances = {c: single(font, name, c)[1] for c in chars}
    out = []
    for a in chars:
        for b in chars:
            # In the clock, a colon is measured between two digits
            before, after = ("0" if name == CLOCK and a == ":" else ""), ("0" if name == CLOCK and b == ":" else "")
            shaped = font.shape(before + a + b + after)
            if len(shaped) != len(before + a + b + after):
                continue
            k = round((shaped[len(before)][1] - advances[a]) * KERN_UNIT / font.em)
            if abs(k) >= KERN_MIN:
                out.append((ord(a), ord(b), k))
    return sorted(out)


def icon_fonts():
    keys = FontData("font_icons", KEY_SIZE, KEY_SIZE, 0, "icons on keys")
    status = FontData("font_status", STATUS_SIZE, STATUS_SIZE, 0, "small icons between texts")
    names = []
    for name, (origin, shapes) in KEY_ICONS.items():
        names.append(name)
        keys.add(ICON_BASE + len(names), 0, 0, draw_icon(shapes, origin, KEY_SIZE, KEY_SIZE), KEY_SIZE)
    for name, (w, origin, shapes) in STATUS_ICONS.items():
        names.append(name)
        status.add(ICON_BASE + len(names), 0, 0, draw_icon(shapes, origin, w, STATUS_SIZE), w)
    return keys, status, names


HEADER = """#ifndef FONTS_H
#define FONTS_H

// Generated by tools/mkfont.py, do not edit by hand.

#include <stdint.h>

#define FONT_ADVANCE_UNIT {advance}  ///< advance widths are given in fractions of a pixel
#define FONT_KERN_UNIT    {kern} ///< kerning is given in fractions of the font size

/**
 * @brief A character of a font
 *
 * The bitmap has 4 bits of opacity per pixel and is packed row by row, upper half of a byte first.
 */
typedef struct
{{
    uint16_t cp;  ///< Unicode code point
    uint8_t w;    ///< width of the bitmap
    uint8_t h;    ///< height of the bitmap
    int8_t xo;    ///< left edge of the bitmap from the pen position
    int8_t yo;    ///< top edge of the bitmap from the top of the line
    uint16_t adv; ///< advance width in 1/FONT_ADVANCE_UNIT pixels
    uint32_t off; ///< start in data[]
}} glyph_t;

/**
 * @brief Correction of the distance between two characters
 */
typedef struct
{{
    uint8_t first;  ///< code point of the left character
    uint8_t second; ///< code point of the right character
    int8_t dist;    ///< correction in 1/FONT_KERN_UNIT of the font size
}} kern_t;

/**
 * @brief A font in a fixed size
 */
typedef struct
{{
    uint8_t size;          ///< font size in pixels
    uint8_t height;        ///< line height
    uint8_t ascent;        ///< baseline from the top of the line
    uint16_t count;        ///< number of characters
    const glyph_t *glyphs; ///< sorted by cp in ascending order
    const uint8_t *data;   ///< packed bitmaps of all characters
    const kern_t *kerns;   ///< sorted by first and second in ascending order, NULL without kerning
    uint16_t nkerns;       ///< number of entries in kerns
}} font_t;

"""


def write(folder, fonts, names):
    width = max(map(len, names)) + 5
    with open(os.path.join(folder, "fonts.h"), "w", encoding="utf-8") as f:
        f.write(HEADER.format(advance=ADVANCE_UNIT, kern=KERN_UNIT))
        for f_ in fonts:
            f.write(f"extern const font_t {f_.name + ';':12} ///< {f_.note}, {f_.size} px, line height {f_.height}\n")
        f.write("\n// Icons as UTF-8 sequences, those with the ending _SMALL, the loudspeaker and MUTE belong to font_status, all others to font_icons\n")
        for i, name in enumerate(names, 1):
            code = "".join(f"\\x{b:02X}" for b in chr(ICON_BASE + i).encode())
            f.write(f"#define {'ICON_' + name:{width}} \"{code}\"\n")
        f.write("\n#endif // FONTS_H\n")
    with open(os.path.join(folder, "fonts.c"), "w", encoding="utf-8") as f:
        f.write("// Generated by tools/mkfont.py, do not edit by hand.\n#include <stddef.h>\n#include \"fonts.h\"\n")
        tables = {}  # fonts with the same distances share a table
        for font in fonts:
            key = tuple(font.kerns)
            if key and key not in tables:
                tables[key] = font.name + "_kerns"
                f.write(f"\nstatic const kern_t {tables[key]}[] = {{\n")
                for i in range(0, len(key), 8):
                    f.write("    " + " ".join(f"{{ {a}, {b}, {k} }}," for a, b, k in key[i:i + 8]) + "\n")
                f.write("};\n")
            font.write(f, tables.get(key))
    return 3 * sum(map(len, tables))


def main():
    p = argparse.ArgumentParser(description="Erzeugt fonts.c und fonts.h.")
    p.add_argument("--out", default=os.path.join(ROOT, "main"))
    p.add_argument("--font", default=FONT_FILE)
    args = p.parse_args()
    if not os.path.exists(args.font):
        sys.exit(f"Schriftdatei {args.font} fehlt.")
    kerns = kerning(Font(args.font, KERN_SIZE, SEMIBOLD), "", KERN_CHARS)
    fonts = []
    for name, size, weight, chars, note in FONTS:
        font = Font(args.font, size, weight)
        fonts.append(text_font(font, name, chars, note))
        fonts[-1].kerns = kerning(font, name, chars) if name == CLOCK else kerns
    keys, status, names = icon_fonts()
    fonts += [keys, status]
    kern_bytes = write(args.out, fonts, names)
    for f in fonts:
        print(f"{f.name:12} {len(f.glyphs):4} Zeichen {f.bytes():6} Byte")
    print(f"Unterschneidung {kern_bytes} Byte")
    print(f"Summe {sum(f.bytes() for f in fonts) + kern_bytes} Byte")


if __name__ == "__main__":
    main()
