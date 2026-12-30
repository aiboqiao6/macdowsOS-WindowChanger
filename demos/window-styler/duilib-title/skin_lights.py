"""Image backends for DuiLib, NIM and GTK title buttons. Coordinates are in DIP."""
import math
import struct
import zlib

COLORS = {'closebtn': '#FFFF5F57', 'minbtn': '#FFFFBD2E',
          'maxbtn': '#FF28C840', 'restorebtn': '#FF28C840'}
DISABLED = '#FF969696'
_MARK = bytes.fromhex('4c3f31')
_PATHS = {'FF5F57': 'M-3 -3L3 3M-3 3L3 -3', 'FFBD2E': 'M-3 0H3', '28C840': 'M-3 0H3M0 -3V3'}


def _face(color, state, inactive=False):
    key = color[-6:].upper()
    rgb = bytes.fromhex('b5b5b5' if inactive else key)
    if state == 'pushed':
        rgb = bytes((n * 197 + 127) // 255 for n in rgb)
    return rgb, key if state in ('hot', 'pushed') else None


def svg(color, state):
    rgb, role = _face(color, state)
    ink = (f'<path d="{_PATHS[role]}" fill="none" stroke="#4c3f31" stroke-width="1.32"/>'
           if role else '')
    return ('<svg xmlns="http://www.w3.org/2000/svg" width="20" height="20" viewBox="0 0 20 20">'
            f'<g transform="translate(10 10)"><circle r="6" fill="#{rgb.hex()}"/>{ink}</g></svg>').encode()


def png(color, state='', *, size=36, radius=18, inactive=False):
    def chunk(tag, data):
        return struct.pack('>I', len(data)) + tag + data + struct.pack('>I', zlib.crc32(tag + data))

    rgb, role = _face(color, state, inactive)
    pixels = bytearray()
    for y in range(size):
        pixels.append(0)
        for x in range(size):
            dx, dy = abs(x + .5 - size / 2), abs(y + .5 - size / 2)
            coverage = radius + .5 - math.hypot(dx, dy)
            if role:
                stroke = (abs(dx - dy) / math.sqrt(2) if role == 'FF5F57' else
                          dy if role == 'FFBD2E' else min(dx, dy))
                weight = max(0, min(1, .5 - max(stroke - .11 * radius, max(dx, dy) - .49 * radius)))
                pixels.extend(round(c + weight * (m - c)) for c, m in zip(rgb, _MARK))
            else:
                pixels.extend(rgb)
            pixels.append(round(255 * max(0, min(1, coverage))))
    header = struct.pack('>IIBBBBB', size, size, 8, 6, 0, 0, 0)
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', header) +
            chunk(b'IDAT', zlib.compress(pixels, 9)) + chunk(b'IEND', b''))
