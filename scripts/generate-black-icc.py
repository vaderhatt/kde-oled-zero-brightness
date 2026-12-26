#!/usr/bin/env python3
"""Generate a minimal ICC v2.4 display profile with an all-zero 256-entry 16-bit VCGT LUT.

When loaded by KWin on an OLED panel, every RGB pixel maps to (0, 0, 0),
turning every subpixel completely off (true 0 nits) with zero latency and
without triggering DPMS wake-on-input.
"""

import struct
import sys
from pathlib import Path


def _s15f16(v: float) -> int:
    return int(round(v * 65536.0))


def _xyz_tag(x: float, y: float, z: float) -> bytes:
    return b"XYZ " + b"\x00\x00\x00\x00" + struct.pack(">iii", _s15f16(x), _s15f16(y), _s15f16(z))


def _desc_tag(text: str) -> bytes:
    raw = text.encode("ascii") + b"\x00"
    # ICC v2 'desc' type: sig(4) + reserved(4) + ascii_len(4) + ascii + unicode(8) + script(69)
    return b"desc" + b"\x00\x00\x00\x00" + struct.pack(">I", len(raw)) + raw + b"\x00" * 77


def _text_tag(text: str) -> bytes:
    return b"text" + b"\x00\x00\x00\x00" + text.encode("ascii") + b"\x00"


def _curv_gamma_tag(gamma: float = 2.2) -> bytes:
    g_u8f8 = int(round(gamma * 256.0))
    return b"curv" + b"\x00\x00\x00\x00" + struct.pack(">IH", 1, g_u8f8)


def _vcgt_zero_tag(entries: int = 256) -> bytes:
    # VCGT table type (0): channels=3, entries=256, entry_size=2 bytes -> 3 * 256 * 2 = 1536 zero bytes
    hdr = b"vcgt" + b"\x00\x00\x00\x00" + struct.pack(">IHHH", 0, 3, entries, 2)
    return hdr + (b"\x00" * (3 * entries * 2))


def build_black_icc() -> bytes:
    tags = [
        (b"desc", _desc_tag("KDE OLED Zero-Brightness (0 nits)")),
        (b"cprt", _text_tag("MIT License")),
        (b"wtpt", _xyz_tag(0.95045, 1.00000, 1.08905)),
        (b"bkpt", _xyz_tag(0.0, 0.0, 0.0)),
        (b"rXYZ", _xyz_tag(0.43607, 0.22249, 0.01392)),
        (b"gXYZ", _xyz_tag(0.38515, 0.71687, 0.09708)),
        (b"bXYZ", _xyz_tag(0.14307, 0.06061, 0.71410)),
        (b"rTRC", _curv_gamma_tag(2.2)),
        (b"gTRC", _curv_gamma_tag(2.2)),
        (b"bTRC", _curv_gamma_tag(2.2)),
        (b"vcgt", _vcgt_zero_tag(256)),
    ]

    header_size = 128
    table_size = 4 + 12 * len(tags)
    offset = header_size + table_size

    tag_entries = []
    payload = bytearray()
    for sig, data in tags:
        tag_entries.append(struct.pack(">4sII", sig, offset, len(data)))
        payload.extend(data)
        pad = (4 - (len(data) % 4)) % 4
        payload.extend(b"\x00" * pad)
        offset += len(data) + pad

    total_size = offset
    header = bytearray(header_size)
    struct.pack_into(">I4sI4s4s4s", header, 0,
                     total_size, b"lcms", 0x02400000, b"mntr", b"RGB ", b"XYZ ")
    struct.pack_into(">HHHHHH", header, 24, 2026, 1, 1, 0, 0, 0)
    header[36:44] = b"acspAPPL"
    struct.pack_into(">iii", header, 68, _s15f16(0.9642), _s15f16(1.0), _s15f16(0.8249))

    return bytes(header) + struct.pack(">I", len(tags)) + b"".join(tag_entries) + bytes(payload)


def main() -> int:
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("data/black.icc")
    out.parent.mkdir(parents=True, exist_ok=True)
    blob = build_black_icc()
    out.write_bytes(blob)
    print(f"Wrote {out} ({len(blob)} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
