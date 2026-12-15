"""Read-only R246 LDR decryption probe; writes analysis output outside this repo.

Usage: python research/r246-l1/r246-decrypt-probe.py FIRMWARE.OP1 OUT_DIR --key OTP_D0_HEX32
The key is 16 OTP-page bytes in displayed hex order. This never patches or repacks
the firmware and never touches an OP-1 device.
"""

import argparse
import functools
import hashlib
import importlib.util
import json
import struct
from pathlib import Path


def load_runtime(path):
    spec = importlib.util.spec_from_file_location("hundekraft_runtime", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def xtea_decipher(eight, key):
    left, right = struct.unpack("<II", eight)
    words = struct.unpack(">IIII", key)
    delta = 0x9E3779B9
    total = (delta * 32) & 0xFFFFFFFF
    mask = 0xFFFFFFFF
    for _ in range(32):
        right = (right - (((((left << 4) & mask) ^ (left >> 5)) + left) ^
                          (total + words[(total >> 11) & 3]))) & mask
        total = (total - delta) & mask
        left = (left - (((((right << 4) & mask) ^ (right >> 5)) + right) ^
                        (total + words[total & 3]))) & mask
    return struct.pack("<II", left, right)


def parse_blocks(raw):
    offset = 0
    blocks = []
    while offset + 16 <= len(raw):
        header = raw[offset:offset + 16]
        flags, target, count, argument = struct.unpack("<IIII", header)
        if header[3] != 0xAD or functools.reduce(int.__xor__, header, 0) != 0:
            raise ValueError(f"Invalid LDR header at {offset:#x}")
        blocks.append((offset, flags, target, count, argument))
        offset += 16 + (0 if flags & 0x100 else count)
    if offset != len(raw):
        raise ValueError(f"LDR parse stopped at {offset:#x} of {len(raw):#x}")
    return blocks


def decrypt_block(raw, offset, count, key):
    start = offset + 16
    result = bytearray(raw[start:start + count])
    for pos in range(0, count, 24):
        eight = raw[start + pos:start + pos + 8]
        if len(eight) != 8:
            raise ValueError("Missing bytes needed for partial encrypted chunk")
        plain = xtea_decipher(eight, key)
        take = min(8, count - pos)
        result[pos:pos + take] = plain[:take]
    return bytes(result)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("firmware", type=Path)
    parser.add_argument("out_dir", type=Path)
    parser.add_argument("--key", required=True, help="32 hex digits from OTP page D0")
    parser.add_argument("--runtime", type=Path,
                        default=Path(r"D:\src\op-1\my repos\hundekraft-source\tools\firmware\runtime.py"))
    args = parser.parse_args()
    if args.out_dir.resolve().is_relative_to(Path(__file__).resolve().parents[2]):
        parser.error("OUT_DIR must be outside the op-1-tools repository")
    key = bytes.fromhex(args.key)
    if len(key) != 16:
        parser.error("--key must contain exactly 16 bytes")
    firmware = args.firmware.read_bytes()
    runtime = load_runtime(args.runtime)
    members = {member.name: payload for member, payload in runtime.unpack(firmware)}
    raw = next(payload for name, payload in members.items() if name.endswith("OP1_vdk.ldr"))
    blocks = parse_blocks(raw)
    encrypted = [block for block in blocks if block[1] & 0x2400 == 0x2400]
    code = [block for block in encrypted if block[2] == 0xFFA00000]
    if len(code) != 1:
        raise ValueError(f"Expected one L1 code block at 0xFFA00000, found {len(code)}")
    offset, flags, target, count, argument = code[0]
    plaintext = decrypt_block(raw, offset, count, key)
    args.out_dir.mkdir(parents=True, exist_ok=True)
    block_dir = args.out_dir / "encrypted_callback_blocks"
    block_dir.mkdir(exist_ok=True)
    decrypted_targets = []
    for block_offset, block_flags, block_target, block_count, _ in encrypted:
        block_plain = decrypt_block(raw, block_offset, block_count, key)
        block_name = f"ldr_{block_offset:06x}_target_{block_target:08x}.bin"
        (block_dir / block_name).write_bytes(block_plain)
        decrypted_targets.append({"ldr_offset": f"{block_offset:#x}",
                                  "target": f"{block_target:#x}",
                                  "size": block_count, "flags": f"{block_flags:#x}",
                                  "sha256": hashlib.sha256(block_plain).hexdigest(),
                                  "file": f"encrypted_callback_blocks/{block_name}"})
    code_path = args.out_dir / "l1_code_ffa00000_decrypted.bin"
    code_path.write_bytes(plaintext)
    report = {
        "firmware_sha256": hashlib.sha256(firmware).hexdigest(),
        "vdk_ldr_sha256": hashlib.sha256(raw).hexdigest(),
        "key_sha256": hashlib.sha256(key).hexdigest(),
        "block_count": len(blocks),
        "encrypted_callback_count": len(encrypted),
        "encrypted_callback_tail_count": sum(block[3] % 24 != 0 for block in encrypted),
        "l1_code": {"ldr_offset": offset, "flags": f"{flags:#x}",
                    "target": f"{target:#x}", "size": count,
                    "sha256": hashlib.sha256(plaintext).hexdigest(),
                    "first_32_bytes": plaintext[:32].hex()},
        "encrypted_targets": decrypted_targets,
    }
    (args.out_dir / "r246_decrypt_manifest.json").write_text(json.dumps(report, indent=2))
    print(json.dumps({key: report[key] for key in report if key != "encrypted_targets"}, indent=2))
    print(f"L1 code: {code_path}")


if __name__ == "__main__":
    main()
