"""Bake the WOPR Command fictional atlas into read-only, one-bit firmware tiles.

Each row of coordinates is one closed landmass, drawn in a 108 by 75 viewport.
Points outside the viewport extend land past the edge on the close-up plates.
Run with Python 3; this generator has no external dependencies.
"""

from pathlib import Path
from random import Random

WIDTH = 108
HEIGHT = 75
STRIDE = (WIDTH + 7) // 8
OUTPUT = Path(__file__).resolve().parents[1] / "src/gfx/wopr_maps.inc"


PLATES = [
    # Long equatorial strait, two islands at the narrow end.
    [
        "-5,4 10,5 21,14 32,12 38,20 54,19 60,25 73,22 72,28 85,27 72,34 54,32 50,40 38,37 32,44 23,38 17,42 8,38 -6,47",
        "35,77 36,64 47,57 46,50 55,53 68,43 75,46 82,40 93,44 96,36 112,36 115,81",
        "89,24 96,21 101,23 96,27",
        "17,52 23,49 28,52 23,56",
    ],
    # Two facing fjord coasts bracket a diagonal shipping channel.
    [
        "-5,-6 64,-4 56,8 46,13 46,19 36,22 42,13 27,21 32,24 20,31 31,30 21,38 24,42 12,49 7,59 -5,58",
        "57,77 62,65 52,67 64,57 66,49 76,44 64,46 78,35 88,32 94,23 105,27 112,23 114,79",
        "40,48 49,42 54,42 46,50",
    ],
    # A chain of large volcanic islands curls around a crater bay.
    [
        "4,20 14,11 29,8 42,11 36,14 26,14 18,20 22,25 15,31 9,29 12,23",
        "32,33 39,24 50,23 54,16 66,14 76,18 78,26 73,29 77,34 67,40 59,38 55,47 45,49 35,44",
        "76,49 84,39 87,34 98,31 103,36 98,43 91,46 91,54 80,58",
        "50,60 61,54 69,55 74,60 66,65 55,66 47,64",
    ],
    # A shelf at the upper left and a bight with three peninsulas below.
    [
        "-4,-3 57,-5 51,7 41,12 37,20 28,21 23,30 18,30 16,23 8,29 -6,30",
        "-4,61 10,52 19,44 26,45 28,48 18,55 36,50 43,39 52,38 49,47 44,54 54,56 64,48 74,48 73,53 59,60 66,67 58,78 -5,80",
        "74,7 84,12 94,11 103,18 101,24 89,25 82,19 77,21 69,15",
    ],
    # North/south continental rift with a shard in its center.
    [
        "-4,-3 30,-4 38,7 34,13 41,22 35,31 40,39 35,47 43,62 33,58 27,62 24,71 13,69 5,79 -5,77",
        "66,-5 111,-4 113,79 82,78 73,64 61,60 64,55 58,47 65,38 59,33 66,25 60,17 66,11",
        "46,27 50,21 55,25 51,35 52,40 48,43 44,36",
    ],
    # A slanted island cape and the southern coral banks.
    [
        "0,5 17,3 24,9 36,10 36,16 48,20 48,24 63,26 71,32 63,35 48,32 39,35 33,29 24,30 20,23 12,21 8,14",
        "3,53 12,45 25,44 35,50 31,57 22,59 17,66 9,63",
        "57,64 63,53 72,50 76,43 84,41 82,48 89,50 81,56 73,57 69,65",
        "81,10 92,12 96,17 104,20 97,24 88,21 83,18",
    ],
    # The map cuts across a forked estuary entering from the east.
    [
        "-5,-6 112,-4 111,21 100,18 84,23 74,18 66,20 56,15 51,18 65,25 75,26 65,31 52,28 36,31 25,27 13,34 -4,34",
        "-4,45 16,44 23,38 36,39 47,33 60,37 69,34 85,38 76,42 62,43 56,48 69,49 79,46 93,51 82,56 70,55 56,61 54,76 -5,77",
        "85,28 95,26 102,29 95,33 88,32",
    ],
    # The outer lip of a caldera, a detached spur, and its central island.
    [
        "8,22 18,13 33,9 51,5 66,9 84,13 93,21 99,32 93,33 85,26 77,22 68,23 61,17 47,16 37,20 28,20 22,28 17,38 20,48 14,53 7,45",
        "26,55 34,50 45,55 55,54 64,58 77,52 84,43 94,40 90,53 82,59 67,66 49,68 39,62 32,63",
        "46,36 52,29 59,32 64,39 56,45 47,43",
    ],
    # Two irregular landmasses separated by a long diagonal gulf.
    [
        "-5,-3 78,-4 70,5 65,6 61,14 47,16 43,23 34,23 34,31 25,37 17,35 12,42 6,42 -6,53",
        "16,78 30,65 29,59 37,57 44,45 52,42 57,31 65,32 70,23 79,23 83,16 94,13 103,17 112,10 112,79",
        "38,40 43,34 48,33 46,38 42,42",
    ],
    # Scattered stepping stones, generally diagonally opposed.
    [
        "7,11 18,6 31,9 33,15 27,18 30,22 20,28 14,25 15,19 8,18",
        "34,24 44,19 52,23 61,21 66,26 61,33 54,36 50,45 44,41 43,35 36,35",
        "61,48 70,40 78,42 85,37 96,39 101,46 93,48 91,55 79,57 75,65 66,66 64,55",
        "5,54 17,47 24,50 34,49 36,55 27,58 19,64 11,63",
    ],
    # Ice cliff and an irregular finger of land across its sound.
    [
        "-3,-6 115,-5 112,22 101,17 88,21 86,16 78,23 66,20 59,25 52,23 45,31 37,27 29,35 19,30 9,35 -6,33",
        "7,78 13,62 27,59 33,51 43,52 51,42 63,38 71,31 83,31 76,38 72,46 61,49 59,55 48,59 47,65 38,67 34,78",
        "88,53 97,46 104,49 101,57 93,59",
    ],
    # Crescent-shaped continents in opposite corners.
    [
        "-4,4 13,0 28,7 40,8 50,16 52,25 46,32 38,35 30,33 37,27 41,22 37,18 25,17 18,13 6,17 -4,15",
        "111,71 94,75 80,69 66,72 54,65 47,55 51,46 60,41 68,41 64,47 57,51 59,58 69,60 75,56 88,61 98,58 111,61",
        "71,17 81,13 88,19 96,22 90,27 78,27 75,23",
        "12,49 23,42 28,46 24,56 17,60 11,56",
    ],
    # Branched main island and adjacent atolls.
    [
        "9,35 18,22 28,21 34,10 42,6 49,9 47,20 56,23 62,15 71,17 69,27 77,34 70,39 62,39 58,46 66,52 61,58 52,51 46,55 43,67 37,63 37,49 29,45 23,48 19,42 12,43",
        "79,49 88,42 98,42 100,50 94,55 90,63 84,60",
        "86,7 96,5 102,11 98,17 87,17 81,12",
    ],
    # A corridor of water cuts through three western shelves.
    [
        "-6,-6 52,-5 53,5 40,11 34,10 32,18 21,19 16,26 7,27 -5,35",
        "-5,45 10,38 20,31 30,32 33,25 42,24 49,17 54,19 50,29 41,34 38,41 29,43 24,51 12,54 -6,63",
        "13,77 21,65 33,61 40,51 48,50 55,40 64,42 68,36 80,39 76,45 65,48 62,57 50,60 48,68 39,77",
        "89,-5 114,-5 115,77 81,78 78,66 88,57 86,48 96,39 90,33 97,23 87,17 91,10",
    ],
    # River delta fingers reach into an open bay.
    [
        "-5,-7 38,-6 41,10 53,14 52,20 62,24 59,27 46,22 46,27 57,33 62,39 52,37 40,30 42,36 50,43 48,47 39,41 32,39 27,31 19,33 11,28 -5,32",
        "15,76 18,60 29,54 39,53 47,58 61,58 66,50 79,44 87,32 99,27 114,27 114,78",
        "67,21 74,15 82,14 84,19 76,24 71,27",
    ],
    # A hook of land around a narrow central island.
    [
        "-5,12 9,13 15,8 29,12 44,9 56,14 65,12 80,16 91,23 94,33 88,43 80,47 75,56 65,59 67,50 76,44 80,36 86,32 81,25 71,27 60,23 52,27 42,21 31,23 26,18 16,22 9,18 -5,21",
        "20,42 32,35 41,35 48,30 59,33 63,37 57,43 49,44 40,52 31,52 25,47",
        "-3,62 11,57 18,60 29,60 37,66 50,67 52,77 -4,77",
    ],
    # Two close-up headlands with an arc of offshore rocks.
    [
        "-5,-5 72,-4 61,10 62,18 53,27 52,37 45,40 43,29 37,30 30,39 17,38 9,46 -4,44",
        "37,79 48,63 57,62 61,51 73,46 76,36 86,40 92,32 101,31 111,24 113,78",
        "69,13 74,8 83,9 83,16 79,18",
        "66,28 70,22 76,21 77,27 70,31",
    ],
    # A tall dogleg island with submerged banks to west and east.
    [
        "45,3 57,6 60,11 69,12 67,20 73,25 69,30 61,32 62,40 54,44 57,52 52,54 54,63 44,69 38,65 40,55 36,49 42,41 39,33 45,28 39,21 44,17 40,11",
        "6,28 13,17 22,14 30,18 27,24 19,28 21,33 13,37 6,35",
        "78,44 88,37 99,36 103,42 95,48 89,49 82,56 75,53",
        "7,63 15,56 22,57 25,62 19,67 12,69",
    ],
    # A fault divides two peninsulas; spurs face into the channel.
    [
        "-6,-4 17,-5 22,7 32,10 34,17 45,16 49,24 56,22 61,31 51,31 47,28 37,30 31,24 26,27 29,35 22,36 16,30 4,33 -4,40",
        "31,78 39,66 37,56 45,49 45,42 52,37 58,44 67,41 68,35 79,29 84,18 92,16 89,25 94,28 103,22 114,22 115,79",
        "62,11 71,6 77,9 74,16 65,19",
    ],
    # A chain of shoals separates two richly notched basins.
    [
        "-4,-5 79,-4 74,6 63,10 61,17 51,16 47,24 38,21 28,25 22,21 12,29 5,24 -4,28",
        "10,43 19,34 29,34 35,30 39,34 32,40 23,40 18,47 10,49",
        "41,52 49,42 61,39 66,31 77,29 81,34 71,39 68,46 58,44 52,52 47,55",
        "18,78 24,66 36,63 40,59 53,62 60,55 72,55 77,48 87,46 91,35 104,30 113,31 114,80",
    ],
]


def coast_vertices(row, rng):
    """Give long coasts short asymmetric bends while retaining their silhouettes."""
    corners = [tuple(map(int, point.split(","))) for point in row.split()]
    result = []
    for (x1, y1), (x2, y2) in zip(corners, corners[1:] + corners[:1]):
        result.append((x1, y1))
        dx, dy = x2 - x1, y2 - y1
        length = (dx * dx + dy * dy) ** 0.5
        subdivisions = max(1, round(length / 4))
        for i in range(1, subdivisions):
            bend = rng.choice((-1.5, -1, 0, 0.5, 1.5))
            f = i / subdivisions
            result.append((round(x1 + dx * f - bend * dy / length),
                           round(y1 + dy * f + bend * dx / length)))
    return result


def land_at(points, x, y):
    inside = False
    for (x1, y1), (x2, y2) in zip(points, points[1:] + points[:1]):
        if (y1 > y) != (y2 > y):
            if x < x1 + (x2 - x1) * (y - y1) / (y2 - y1):
                inside = not inside
    return inside


def bake(index, rows):
    rng = Random(14017 + index * 937)
    polygons = [coast_vertices(row, rng) for row in rows]
    # A one-pixel border allows coasts to be clipped by the viewport naturally.
    land = [[any(land_at(poly, x + 0.5, y + 0.5) for poly in polygons)
             for x in range(-1, WIDTH + 1)] for y in range(-1, HEIGHT + 1)]
    tile = bytearray(STRIDE * HEIGHT)
    for y in range(HEIGHT):
        for x in range(WIDTH):
            ix, iy = x + 1, y + 1
            if not land[iy][ix]:
                continue
            coast = not (land[iy][ix-1] and land[iy][ix+1] and
                         land[iy-1][ix] and land[iy+1][ix])
            stipple = (y + index) % 4 == 0 and (x + (y + index) // 4 * 3) % 7 == 0
            if coast or stipple:
                tile[y * STRIDE + x // 8] |= 0x80 >> (x % 8)
    return tile


def main():
    text = [
        "// Generated by tools/compile_wopr_atlas.py. Twenty fictional monochrome maps.",
        "#pragma once",
        "#include <stdint.h>",
        "",
        "namespace wopr_command_atlas {",
        "constexpr unsigned Width = 108, Height = 75, Count = 20;",
        "constexpr unsigned Stride = (Width + 7) / 8;",
        "static constexpr uint8_t maps[Count][Stride * Height] = {",
    ]
    assert len(PLATES) == 20
    for index, rows in enumerate(PLATES):
        tile = bake(index, rows)
        text.append("    { // Plate %02d" % (index + 1))
        for start in range(0, len(tile), STRIDE):
            text.append("        " + ", ".join(f"0x{b:02x}" for b in tile[start:start+STRIDE]) + ",")
        text.append("    },")
    text += [
        "};",
        "",
        "inline bool ink(unsigned index, int x, int y) {",
        "    if (index >= Count || unsigned(x) >= Width || unsigned(y) >= Height) return false;",
        "    return (maps[index][unsigned(y) * Stride + unsigned(x) / 8] & (0x80 >> (x % 8))) != 0;",
        "}",
        "} // namespace wopr_command_atlas",
    ]
    OUTPUT.write_bytes(("\n".join(text) + "\n").encode("ascii"))


if __name__ == "__main__":
    main()
