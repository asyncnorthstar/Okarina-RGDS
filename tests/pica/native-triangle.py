"""Check the constant triangle's entire coverage mask at double resolution."""
from pathlib import Path
import runpy
import sys

here = Path(__file__).parent
capture = runpy.run_path(here / 'make-capture.py')
read = runpy.run_path(here / 'png-upscale.py')['read']
width, height, rows = read(sys.argv[1])
if (width, height) != (640, 480):
    sys.exit(f"native-triangle: unexpected size {width}x{height}")

# Vertex coordinates in eighths of a guest pixel. The second triangle
# overwrites the first. Its constant colour cannot occur in the first
# triangle, where the three interpolated channels sum to about 255.
points = [(int(8*x), int(8*y)) for x, y, *_ in capture['TRI_VERTICES'][3:]]
colour = capture['TRI_CONSTANT'].to_bytes(4, 'little')
edges = [(x, y, u-x, v-y) for (x, y), (u, v) in zip(points, points[1:] + points[:1])]
for y, row in enumerate(rows):
    for x in range(width):
        # Undo the screen rotation. Centres lie at 1/4 or 3/4, never on an edge.
        px, py = 4*(height-1-y) + 2, 4*(width-1-x) + 2
        inside = all(dx*(py-v) > dy*(px-u) for u, v, dx, dy in edges)
        if inside != (row[4*x:4*x+4] == colour):
            sys.exit(f"native-triangle: wrong coverage at ({x}, {y}), expected inside={inside}")
print("native-triangle: exact 640x480 coverage")
