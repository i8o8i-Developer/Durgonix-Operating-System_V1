#!/usr/bin/env python3
"""Convert Raw DOS Disk Images Into Deterministic-UUID VirtualBox VDI Images."""

import os
import struct
import subprocess
import sys
import uuid

VDI_SIGNATURE = 0xBEDA107F
VDI_UUID_CREATE_OFFSET = 0x188
VDI_UUID_MODIFY_OFFSET = 0x198


def convert_to_vdi(raw_path: str, vdi_path: str, fixed_uuid_str: str) -> None:
    target_uuid = uuid.UUID(fixed_uuid_str)
    if os.path.exists(vdi_path):
        try:
            with open(vdi_path, "rb") as existing_file:
                header = existing_file.read(512)
            if len(header) >= VDI_UUID_MODIFY_OFFSET + 16:
                sig = struct.unpack_from("<I", header, 0x40)[0]
                if sig == VDI_SIGNATURE and not fixed_uuid_str:
                    target_uuid = uuid.UUID(bytes_le=header[VDI_UUID_CREATE_OFFSET:VDI_UUID_MODIFY_OFFSET])
        except OSError:
            pass

    tmp_vdi = f"{vdi_path}.tmp"
    if os.path.exists(tmp_vdi):
        os.remove(tmp_vdi)

    subprocess.run(
        ["qemu-img", "convert", "-f", "raw", "-O", "vdi", raw_path, tmp_vdi],
        check=True,
    )

    uuid_bytes = target_uuid.bytes_le
    with open(tmp_vdi, "r+b") as vdi_file:
        header = vdi_file.read(512)
        if len(header) < VDI_UUID_MODIFY_OFFSET + 16:
            raise RuntimeError("Invalid VDI Header Length")
        sig = struct.unpack_from("<I", header, 0x40)[0]
        if sig != VDI_SIGNATURE:
            raise RuntimeError(f"Unexpected VDI Signature: 0x{sig:08x}")
        vdi_file.seek(VDI_UUID_CREATE_OFFSET)
        vdi_file.write(uuid_bytes)
        vdi_file.seek(VDI_UUID_MODIFY_OFFSET)
        vdi_file.write(uuid_bytes)

    os.replace(tmp_vdi, vdi_path)
    print(f"[DOS BUILD] Generated VDI Image: {vdi_path} (UUID={{{target_uuid}}})")


if __name__ == "__main__":
    if len(sys.argv) != 4:
        print(f"Usage: {sys.argv[0]} <RawImage> <OutputVdi> <FixedUuid>", file=sys.stderr)
        sys.exit(1)
    convert_to_vdi(sys.argv[1], sys.argv[2], sys.argv[3])
