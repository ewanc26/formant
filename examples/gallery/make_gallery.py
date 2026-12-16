#!/usr/bin/env python3
"""Draws a midsagittal wireframe head for each sound as one SVG grid.

Reads JSON lines from tract_areas (stdin), one {"sound", "kind", "areas"} per
line, and writes SVG to stdout. Each tract is the illustrative area function
from the articulatory model: its width at each section is proportional to the
section area, laid along a fixed centreline from glottis (bottom) to lips (right).
Standard library only. Illustrative, not a measurement of any speaker.
"""
import json
import math
import sys

# Head profile in centimetres, x forward (towards the lips), y up.
HEAD = [
    (-10, 0), (-10.5, 6), (-9, 12), (-5, 17), (0, 19.5), (5, 18.5), (8, 15),
    (9.5, 11), (10.2, 7), (11, 3.2), (10.2, 1.2), (9.6, 0.4), (10, -0.3),
    (9.4, -1.2), (9.2, -2.2), (8.4, -3.5), (6.5, -5.5), (5, -7.5), (4.2, -11),
    (4, -16), (-4, -16), (-7, -13), (-9, -8), (-10, -3),
]
# Vocal-tract centreline: glottis, pharynx, tongue body, palate, lips.
CENTRE = [(0, -13), (-2.5, -6), (-3, -1), (-0.5, 1.5), (3, 3), (6.5, 2.5), (9.5, -0.5)]
MAX_WIDTH_CM = 2.2  # displayed width of the widest section
CELL_W, CELL_H = 170, 230
SCALE = 5.0         # pixels per centimetre
COLS = 8


def bspline(points, samples):
    """Uniform cubic B-spline through the control points (drawing approximation)."""
    n = len(points)
    out = []
    for s in range(samples):
        t = (n - 3) * s / (samples - 1) if samples > 1 else 0.0
        t = min(t, n - 3 - 1e-12)
        seg = int(t)
        u = t - seg
        p = [points[seg + k] for k in range(4)]
        b = [
            (1 - u) ** 3 / 6,
            (3 * u ** 3 - 6 * u ** 2 + 4) / 6,
            (-3 * u ** 3 + 3 * u ** 2 + 3 * u + 1) / 6,
            u ** 3 / 6,
        ]
        x = sum(b[k] * p[k][0] for k in range(4))
        y = sum(b[k] * p[k][1] for k in range(4))
        out.append((x, y))
    return out


def to_px(x, y, ox, oy):
    return ox + (x + 11.5) * SCALE, oy + 26 + (19.5 - y) * SCALE


def tract_polygon(areas):
    centre = bspline(CENTRE, len(areas))
    peak = max(areas) or 1.0
    left, right = [], []
    for i, (x, y) in enumerate(centre):
        if i + 1 < len(centre):
            dx, dy = centre[i + 1][0] - x, centre[i + 1][1] - y
        else:
            dx, dy = x - centre[i - 1][0], y - centre[i - 1][1]
        length = math.hypot(dx, dy) or 1.0
        nx, ny = -dy / length, dx / length
        half = 0.5 * MAX_WIDTH_CM * areas[i] / peak
        left.append((x + nx * half, y + ny * half))
        right.append((x - nx * half, y - ny * half))
    return left + right[::-1]


def cell(index, sound, kind, areas):
    col, row = index % COLS, index // COLS
    ox, oy = col * CELL_W, row * CELL_H
    head = " ".join(
        "%.1f,%.1f" % to_px(x, y, ox, oy) for x, y in HEAD
    )
    tract = " ".join(
        "%.1f,%.1f" % to_px(x, y, ox, oy) for x, y in tract_polygon(areas)
    )
    glottis = to_px(0, -16.5, ox, oy)
    label_y = oy + CELL_H - 14
    return (
        f'<g>'
        f'<rect x="{ox + 4}" y="{oy + 4}" width="{CELL_W - 8}" height="{CELL_H - 8}" '
        f'fill="none" stroke="#e2e2e2"/>'
        f'<polygon points="{head}" fill="none" stroke="#3b4a5a" stroke-width="1.2"/>'
        f'<line x1="{ox + 30}" y1="{oy + 92}" x2="{ox + 140}" y2="{oy + 92}" stroke="#c9d3de" stroke-width="0.6"/>'
        f'<line x1="{ox + 30}" y1="{oy + 122}" x2="{ox + 140}" y2="{oy + 122}" stroke="#c9d3de" stroke-width="0.6"/>'
        f'<polygon points="{tract}" fill="#d6453f" fill-opacity="0.75" stroke="#8c1c18" stroke-width="0.6"/>'
        f'<circle cx="{glottis[0]:.1f}" cy="{glottis[1]:.1f}" r="2.5" fill="#1f6feb"/>'
        f'<text x="{ox + CELL_W / 2}" y="{label_y}" font-size="13" text-anchor="middle" '
        f'font-family="Helvetica, Arial, sans-serif" fill="#222">{sound}</text>'
        f'<text x="{ox + CELL_W / 2}" y="{label_y + 13}" font-size="9" text-anchor="middle" '
        f'font-family="Helvetica, Arial, sans-serif" fill="#666">{kind}</text>'
        f'</g>'
    )


def main():
    rows = [json.loads(line) for line in sys.stdin if line.strip()]
    rows_count = (len(rows) + COLS - 1) // COLS
    width, height = COLS * CELL_W, rows_count * CELL_H + 40
    parts = [
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" '
        f'viewBox="0 0 {width} {height}">',
        f'<rect width="{width}" height="{height}" fill="#ffffff"/>',
        f'<text x="12" y="{height - 14}" font-size="11" font-family="Helvetica, Arial, sans-serif" '
        f'fill="#555">Midsagittal head, glottis (blue) to lips. Red: illustrative tract '
        f'from the area model; width follows section area. Not a measurement.</text>',
    ]
    for i, row in enumerate(rows):
        parts.append(cell(i, row["sound"], row["kind"], row["areas"]))
    parts.append("</svg>")
    sys.stdout.write("\n".join(parts) + "\n")


if __name__ == "__main__":
    main()
