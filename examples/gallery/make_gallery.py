#!/usr/bin/env python3
"""Draws a midsagittal wireframe head for each sound as one SVG grid.

Reads JSON lines from tract_areas (stdin), one {"sound", "kind", "areas"} per
line, and writes SVG to stdout.

Convention (linguistics textbooks): the head faces left, so the lips are on the
left and the back of the head is on the right. Landmarks are drawn as contours:
skull and face outline, nose, nostril, lips, teeth, hard palate, velum, uvula,
pharyngeal wall and larynx. The vocal tract is drawn as a filled band whose
width follows the section areas from the illustrative area model
(include/formant/area.h), with its walls outlined. Standard library only.

Illustrative. The head and landmarks are hand-placed; the tract is not a measurement.
"""
import json
import math
import sys

# Midsagittal coordinates in centimetres: x forward (towards the lips), y up.
SKULL = [(-10.5, 2), (-10.5, 7), (-9, 12.5), (-5, 17), (0, 19.5), (5, 18.5), (7.5, 14.5)]
FACE = [(7.5, 14.5), (8.4, 11.5), (9.2, 8.5), (10.6, 5.0), (11.3, 2.8), (10.3, 1.8),
        (10.0, 0.8), (9.6, 0.0), (9.5, -0.6), (9.7, -1.4), (9.0, -2.6), (9.2, -4.2),
        (7.5, -6.2), (5.0, -8.5), (4.0, -16)]
NECK_BACK = [(4.0, -16), (-4, -16), (-7, -13), (-9, -8), (-10.5, -3), (-10.5, 2)]
NOSTRIL = [(10.3, 2.4), (10.7, 2.2), (10.6, 1.6)]
NASAL_CAVITY = [(10.3, 2.6), (7.0, 5.6), (0.5, 5.6), (-2.5, 4.4), (-3.0, 2.8)]
HARD_PALATE = [(7.0, 1.2), (4.5, 2.5), (2.2, 3.2), (0.0, 3.4), (-1.6, 2.4)]
UVULA = [(-1.6, 2.4), (-2.0, 1.0), (-1.7, 0.2)]
PHARYNX_WALL = [(-3.0, 2.8), (-3.8, -1.0), (-3.6, -6.0), (-3.0, -10.0), (-1.5, -13.5)]
TEETH_UPPER = [(8.2, 0.2), (8.9, 0.1), (9.0, -0.9), (8.3, -0.8)]
TEETH_LOWER = [(8.5, -1.2), (9.0, -1.1), (9.1, -2.1), (8.6, -2.0)]
LARYNX = [(-1.0, -12.0), (1.2, -12.5), (1.6, -15.0), (-0.6, -16.2), (-2.0, -14.5)]
# Vocal-tract centreline: glottis, pharynx, tongue body, palate, lips.
CENTRE = [(0, -12.5), (-2.5, -6), (-3, -1), (-0.5, 1.5), (3, 3), (6.5, 2.5), (9.5, -0.5)]
MAX_WIDTH_CM = 2.2  # displayed width of the widest section
CELL_W, CELL_H = 170, 240
SCALE = 5.0         # pixels per centimetre
COLS = 8
ORIGIN_X = 12.0     # x in cm that sits at the left edge of the head box


def bspline(points, samples):
    """Clamped uniform cubic B-spline: repeating the end points makes the curve start
    and finish on the first and last control point, as formant::bsplineCurve does."""
    points = [points[0]] * 2 + list(points) + [points[-1]] * 2
    n = len(points)
    out = []
    for s in range(samples):
        t = (n - 3) * s / (samples - 1) if samples > 1 else 0.0
        t = min(t, n - 3 - 1e-12)
        seg = int(t)
        u = t - seg
        p = [points[seg + k] for k in range(4)]
        b = [(1 - u) ** 3 / 6, (3 * u ** 3 - 6 * u ** 2 + 4) / 6,
             (-3 * u ** 3 + 3 * u ** 2 + 3 * u + 1) / 6, u ** 3 / 6]
        out.append((sum(b[k] * p[k][0] for k in range(4)), sum(b[k] * p[k][1] for k in range(4))))
    return out


def px(point, ox, oy):
    x, y = point
    return ox + (ORIGIN_X - x) * SCALE, oy + 26 + (19.5 - y) * SCALE


def path(points, ox, oy, closed=False):
    coords = " ".join("%.1f,%.1f" % px(p, ox, oy) for p in points)
    return coords


def polyline(points, ox, oy, colour, width=1.0, fill="none", opacity=1.0, closed=False):
    tag = "polygon" if closed else "polyline"
    return (f'<{tag} points="{path(points, ox, oy)}" fill="{fill}" fill-opacity="{opacity}" '
            f'stroke="{colour}" stroke-width="{width}" stroke-linejoin="round"/>')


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
    return left, right


def cell(index, sound, kind, areas):
    col, row = index % COLS, index // COLS
    ox, oy = col * CELL_W, row * CELL_H
    parts = [f'<g>', f'<rect x="{ox + 4}" y="{oy + 4}" width="{CELL_W - 8}" height="{CELL_H - 8}" '
                     f'fill="none" stroke="#e6e6e6"/>']
    # Head contour, face, neck: one wireframe stroke.
    parts.append(polyline(SKULL + FACE[1:] + NECK_BACK[1:], ox, oy, "#3b4a5a", 1.2))
    # Nasal cavity and tract: shaded regions behind the walls.
    parts.append(polyline(NASAL_CAVITY, ox, oy, "#5b8fc7", 2.0, opacity=0.6))
    left, right = tract_polygon(areas)
    parts.append(polyline(left + right[::-1], ox, oy, "#8c1c18", 0.6, fill="#d6453f", opacity=0.7, closed=True))
    # Landmarks.
    parts.append(polyline(HARD_PALATE, ox, oy, "#3b4a5a", 1.0))
    parts.append(polyline(UVULA, ox, oy, "#3b4a5a", 1.0))
    parts.append(polyline(PHARYNX_WALL, ox, oy, "#3b4a5a", 1.0))
    parts.append(polyline(NOSTRIL, ox, oy, "#3b4a5a", 1.0))
    parts.append(polyline(TEETH_UPPER, ox, oy, "#777", 0.8, fill="#fff", closed=True))
    parts.append(polyline(TEETH_LOWER, ox, oy, "#777", 0.8, fill="#fff", closed=True))
    parts.append(polyline(LARYNX, ox, oy, "#3b4a5a", 0.8, closed=True))
    glottis = px((0, -12.5), ox, oy)
    parts.append(f'<circle cx="{glottis[0]:.1f}" cy="{glottis[1]:.1f}" r="2.2" fill="#1f6feb"/>')
    label_y = oy + CELL_H - 18
    parts.append(f'<text x="{ox + CELL_W / 2}" y="{label_y}" font-size="13" text-anchor="middle" '
                 f'font-family="Helvetica, Arial, sans-serif" fill="#222">{sound}</text>')
    parts.append(f'<text x="{ox + CELL_W / 2}" y="{label_y + 13}" font-size="9" text-anchor="middle" '
                 f'font-family="Helvetica, Arial, sans-serif" fill="#666">{kind}</text>')
    parts.append('</g>')
    return "".join(parts)


def main():
    rows = [json.loads(line) for line in sys.stdin if line.strip()]
    rows_count = (len(rows) + COLS - 1) // COLS
    width, height = COLS * CELL_W, rows_count * CELL_H + 40
    parts = [
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" '
        f'viewBox="0 0 {width} {height}">',
        f'<rect width="{width}" height="{height}" fill="#ffffff"/>',
        f'<text x="12" y="{height - 14}" font-size="11" font-family="Helvetica, Arial, sans-serif" '
        f'fill="#555">Midsagittal head facing left: lips left, glottis (blue) bottom. '
        f'Red: illustrative tract from the area model. Blue band: nasal cavity. Not a measurement.</text>',
    ]
    for i, row in enumerate(rows):
        parts.append(cell(i, row["sound"], row["kind"], row["areas"]))
    parts.append("</svg>")
    sys.stdout.write("\n".join(parts) + "\n")


if __name__ == "__main__":
    main()
