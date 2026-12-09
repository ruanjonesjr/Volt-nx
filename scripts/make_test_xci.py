import struct
from pathlib import Path

buf = bytearray(0x130)
buf[0x100:0x104] = b"HEAD"
buf[0x10D] = 0x01
sectors = 2048
buf[0x114:0x118] = struct.pack("<I", sectors)

out_path = Path("build/sample_test.xci")
out_path.parent.mkdir(parents=True, exist_ok=True)
out_path.write_bytes(buf)
print(f"Gerado: {out_path} ({out_path.stat().st_size} bytes)")
