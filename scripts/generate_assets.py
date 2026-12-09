#!/usr/bin/env python3
import argparse
from pathlib import Path

def main():
    parser = argparse.ArgumentParser(description="Gera assets base do VOLT-NX")
    parser.add_argument("--pack-mb", type=int, default=1, help="Tamanho do pacote binario em MB (ex: 64)")
    args = parser.parse_args()

    assets_dir = Path("android/assets")
    assets_dir.mkdir(parents=True, exist_ok=True)

    # Configuracoes e tabelas base do emulador
    (assets_dir / "profiles.cfg").write_text(
        "emulator=VOLT-NX\n"
        "arch=aarch64\n"
        "gpu_backend=vulkan_1_1\n"
        "hle_mode=basic_svc\n"
        "viewport=1280x720\n",
        encoding="utf-8",
    )

    pack_path = assets_dir / "volt_nx_pack.bin"
    target_bytes = max(0, args.pack_mb) * 1024 * 1024
    header = b"VNXPACK1"
    chunk_size = 1024 * 1024
    pattern = (bytes(range(256)) * 4096)[:chunk_size]

    written = 0
    with pack_path.open("wb") as out:
        if target_bytes >= len(header):
            out.write(header)
            written += len(header)
        while written < target_bytes:
            step = min(chunk_size, target_bytes - written)
            out.write(pattern[:step])
            written += step

    print(f"Assets gerados em {assets_dir} ({written / (1024*1024):.1f} MB)")

if __name__ == "__main__":
    main()
