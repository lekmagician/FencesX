# Generates src/app.ico (16-256 px, PNG entries) and a preview. Needs Pillow.
# Design: rounded-square badge with a blue-to-violet gradient holding a 2x2 grid of white tiles
# (a "fence" of icons). The colored badge reads on both light and dark taskbars.
import io, struct, sys
from PIL import Image, ImageDraw

def render(n):
    k = 8; N = n * k  # supersample for smooth edges
    img = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    m = round(N * (0.03 if n >= 32 else 0.0))
    r = N * 0.24
    grad = Image.new("RGBA", (N, N))
    gp = grad.load()
    c0, c1 = (0x3A, 0x7B, 0xFF), (0x8A, 0x4D, 0xFF)  # blue -> violet, top-left to bottom-right
    for y in range(N):
        for x in range(0, N):
            t = (x + y) / (2 * N - 2)
            gp[x, y] = tuple(int(a + (b - a) * t) for a, b in zip(c0, c1)) + (255,)
    mask = Image.new("L", (N, N), 0)
    ImageDraw.Draw(mask).rounded_rectangle([m, m, N - 1 - m, N - 1 - m], r, fill=255)
    img.paste(grad, (0, 0), mask)
    tiles = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    d = ImageDraw.Draw(tiles)
    inner = N - 2 * m
    pad = inner * (0.22 if n >= 24 else 0.2)
    gap = inner * (0.10 if n >= 24 else 0.12)
    cell = (inner - 2 * pad - gap) / 2
    tr = cell * 0.28
    for i in range(2):
        for j in range(2):
            x0 = m + pad + j * (cell + gap); y0 = m + pad + i * (cell + gap)
            a = 255 if (i, j) != (1, 1) else 150  # one dimmer tile adds depth
            d.rounded_rectangle([x0, y0, x0 + cell, y0 + cell], tr, fill=(255, 255, 255, a))
    img.alpha_composite(tiles)  # blend, so the dimmer tile tints the badge instead of punching a hole
    return img.resize((n, n), Image.LANCZOS)

sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
pngs = []
for n in sizes:
    b = io.BytesIO(); render(n).save(b, "PNG"); pngs.append((n, b.getvalue()))
out = struct.pack("<HHH", 0, 1, len(pngs)); off = 6 + 16 * len(pngs)
for n, d in pngs:
    out += struct.pack("<BBBBHHII", n % 256, n % 256, 0, 0, 1, 32, len(d), off); off += len(d)
open(sys.argv[1], "wb").write(out + b"".join(d for _, d in pngs))
if len(sys.argv) > 2:  # preview sheet on light and dark backgrounds
    sheet = Image.new("RGBA", (sum(sizes) + 10 * len(sizes) + 10, 2 * 266), (243, 243, 243, 255))
    ImageDraw.Draw(sheet).rectangle([0, 266, sheet.width, 2 * 266], fill=(32, 32, 32, 255))
    x = 10
    for n in sizes:
        im = render(n)
        sheet.alpha_composite(im, (x, 5)); sheet.alpha_composite(im, (x, 271)); x += n + 10
    sheet.save(sys.argv[2])
