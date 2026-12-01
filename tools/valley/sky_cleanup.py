# Removes a modern object from the sky panorama (a small aircraft of kloppenheim_06_puresky):
# the rectangle is replaced by the sky just left of it, with a soft edge.
#   blender -b --factory-startup --python sky_cleanup.py -- assets/valley/tex/sky.jpg x0 y0 x1 y1
# Pixel rectangle in image coordinates (row 0 at the top).
import bpy, sys
import numpy as np

argv = sys.argv[sys.argv.index('--') + 1:]
path = argv[0]
x0, y0, x1, y1 = (int(v) for v in argv[1:5])
img = bpy.data.images.load(path)
W, H = img.size
px = np.array(img.pixels[:], dtype=np.float32).reshape(H, W, 4)[::-1].copy()  # top-to-bottom
w = x1 - x0
src = px[y0:y1, x0 - w:x0].copy()
ys, xs = np.mgrid[y0:y1, x0:x1]
fy = np.minimum(ys - y0, y1 - 1 - ys) / max(1, (y1 - y0) / 4)
fx = np.minimum(xs - x0, x1 - 1 - xs) / max(1, w / 4)
a = np.clip(np.minimum(fx, fy), 0, 1)[..., None]
px[y0:y1, x0:x1] = px[y0:y1, x0:x1] * (1 - a) + src * a
img.pixels = px[::-1].ravel()
img.file_format = 'JPEG'
try:
    img.save(quality=92)
except TypeError:
    img.save()
print('CLEANED', path, x0, y0, x1, y1)
