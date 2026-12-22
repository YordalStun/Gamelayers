# Packs the PNGs from make-icon.js into client/res/gamelayers.ico.
import sys
from PIL import Image
src, dst = sys.argv[1], sys.argv[2]
sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
imgs = [Image.open(f"{src}/icon-{s}.png").convert("RGBA") for s in sizes]
imgs[-1].save(dst, format="ICO", sizes=[(s, s) for s in sizes], append_images=imgs[:-1])
print("wrote", dst)
