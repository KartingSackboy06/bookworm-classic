#!/usr/bin/env python3
"""Writes tests/io_fixture.bin with an encoder that is independent of the C++ reader (Python struct + hand-made .NET string format)."""
import struct, sys
def s7(n):
    out = bytearray()
    while True:
        b = n & 0x7F; n >>= 7
        out.append(b | (0x80 if n else 0))
        if not n: return bytes(out)
def dstr(s):
    b = s.encode('utf-8'); return s7(len(b)) + b
d = bytearray()
d += struct.pack('<iiii', 0, -1, 2147483647, -2147483648)
d += struct.pack('<II', 4294967295, 1)
d += struct.pack('<hH', -2, 65535)
d += struct.pack('<qQq', -5, 18446744073709551615, 9223372036854775807)
d += struct.pack('<fd', 1.5, 3.141592653589793)
d += struct.pack('<f', -0.1)
d += struct.pack('<??BB', True, False, 200, 253)        # bool, bool, byte 200, sbyte -3 (=253)
d += dstr('') + dstr('Hello') + dstr('caf\u00e9 \u20ac \U0001F600') + dstr('x' * 200) + dstr('y' * 16384)
d += bytes([1, 2, 3, 4, 5])
d += 'a\u00e9\u20ac'.encode('utf-8')
open(sys.argv[1] if len(sys.argv) > 1 else 'tests/io_fixture.bin', 'wb').write(d)
print('wrote fixture,', len(d), 'bytes')
