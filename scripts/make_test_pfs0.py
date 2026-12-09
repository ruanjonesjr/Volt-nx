import struct
from pathlib import Path

entries = [
    ("main.nca", b"NCA_FAKE_CODE_DATA"),
    ("control.nacp", b"NACP_META_DATA_1234"),
]

str_table = bytearray()
offsets_in_str = []
for name, _ in entries:
    offsets_in_str.append(len(str_table))
    str_table.extend(name.encode("utf-8") + b"\x00")

while len(str_table) % 8 != 0:
    str_table.append(0)

header = struct.pack("<4sII", b"PFS0", len(entries), len(str_table))
entry_table = bytearray()
raw_data = bytearray()

current_offset = 0
for (_, payload), name_off in zip(entries, offsets_in_str):
    entry_table.extend(struct.pack("<QQII", current_offset, len(payload), name_off, 0))
    raw_data.extend(payload)
    current_offset += len(payload)

out_path = Path("build/sample_test.nsp")
out_path.parent.mkdir(parents=True, exist_ok=True)
out_path.write_bytes(header + entry_table + str_table + raw_data)
print(f"Gerado: {out_path} ({out_path.stat().st_size} bytes)")
