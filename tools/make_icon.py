# Generates src/app.ico (16/32/48 px, 32-bit) with no dependencies.
import struct, sys
def pixel(x, y, n):
    m = max(1, n // 16)
    if x < m or y < m or x >= n - m or y >= n - m: return (0, 0, 0, 0)          # transparent margin
    if y < m + n // 5: return (230, 160, 60, 255)                                # title bar (BGRA: blue)
    gx, gy = (x - m) * 3 // (n - 2 * m), (y - m - n // 5) * 2 // (n - 2 * m - n // 5)
    cx = m + (2 * gx + 1) * (n - 2 * m) // 6; cy = m + n // 5 + (2 * gy + 1) * (n - 2 * m - n // 5) // 4
    if abs(x - cx) <= n // 10 and abs(y - cy) <= n // 10: return (240, 235, 230, 255)  # icon tiles
    return (50, 40, 34, 255)                                                     # dark body
def image(n):
    rows = [b"".join(struct.pack("4B", *pixel(x, n - 1 - y, n)) for x in range(n)) for y in range(n)]
    mask = b"\0" * (((n + 31) // 32) * 4 * n)
    return struct.pack("<IiiHHIIiiII", 40, n, 2 * n, 1, 32, 0, 0, 0, 0, 0, 0) + b"".join(rows) + mask
imgs = [(n, image(n)) for n in (16, 32, 48)]
out = struct.pack("<HHH", 0, 1, len(imgs)); off = 6 + 16 * len(imgs)
for n, d in imgs: out += struct.pack("<BBBBHHII", n, n, 0, 0, 1, 32, len(d), off); off += len(d)
open(sys.argv[1], "wb").write(out + b"".join(d for _, d in imgs))
