#!/usr/bin/env python3
"""Check an apartment OTA app and its rollback app against trusted SHA-256 values."""

import argparse
import hashlib
from pathlib import Path
import struct

CHIP_ID = {"radar": 13, "touchscreen": 0}
APP_MAGIC = 0xABCD5432
SLOT_BYTES = 0x1C0000


def verify(path: Path, role: str, expected_hash: str) -> str:
    with path.open("rb") as stream:
        header = stream.read(36)
        if (
            len(header) != 36
            or header[0] != 0xE9
            or struct.unpack_from("<H", header, 12)[0] != CHIP_ID[role]
            or struct.unpack_from("<I", header, 32)[0] != APP_MAGIC
        ):
            raise ValueError(f"{path.name} is not a {role} OTA app")
        if path.stat().st_size > SLOT_BYTES:
            raise ValueError(f"{path.name} exceeds the apartment OTA partition")
        stream.seek(0)
        actual = hashlib.file_digest(stream, "sha256").hexdigest()
    if actual != expected_hash.lower():
        raise ValueError(f"{path.name} differs from its trusted SHA-256 value")
    return actual


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("role", choices=CHIP_ID)
    parser.add_argument("app", type=Path)
    parser.add_argument("sha256")
    parser.add_argument("rollback", type=Path)
    parser.add_argument("rollback_sha256")
    args = parser.parse_args()
    try:
        verify(args.app, args.role, args.sha256)
        verify(args.rollback, args.role, args.rollback_sha256)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(f"Verified the {args.role} app and rollback app.")


if __name__ == "__main__":
    main()
