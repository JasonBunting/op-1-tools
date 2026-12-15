"""Compare an emulator or CRC-framed hardware L1 dump with offline R246.

Usage: python research/r246-l1/r246-compare-l1.py OFFLINE_L1.bin DUMP_DIR_OR_FILE REPORT.json
The report contains hashes and difference ranges, not firmware bytes.
"""

import argparse
import hashlib
import importlib.util
import json
from pathlib import Path


def load_capture(path, receiver):
    if path.is_dir():
        bank_a = (path / "l1_inst_a.bin").read_bytes()
        bank_b = (path / "l1_inst_b.bin").read_bytes()
        if len(bank_a) != 0x8000 or len(bank_b) != 0x4000:
            raise ValueError("Expected 32 KB L1 instruction A and 16 KB L1 instruction B")
        return bank_a + bank_b, "emulator L1 instruction banks; no capture CRC available"
    raw = path.read_bytes()
    if raw[:4] != b"OP1D":
        return raw, "raw L1I; no capture CRC available"
    spec = importlib.util.spec_from_file_location("l1dump_rx", receiver)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    regions, _ = module.parse_image(raw)
    l1 = [region for region in regions if region["tag"] == "L1I0"]
    if len(l1) != 1 or l1[0]["addr"] != 0xFFA00000:
        raise ValueError("Capture must contain one L1I0 region at 0xFFA00000")
    return l1[0]["data"], "OP1D image; region and image CRC verified"


def diff_ranges(expected, observed):
    ranges = []
    index = 0
    while index < len(expected):
        if expected[index] == observed[index]:
            index += 1
            continue
        start = index
        while index < len(expected) and expected[index] != observed[index]:
            index += 1
        ranges.append({"start": f"{0xFFA00000 + start:#x}",
                       "end": f"{0xFFA00000 + index:#x}",
                       "bytes": index - start})
    return ranges


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("offline_l1", type=Path)
    parser.add_argument("capture", type=Path)
    parser.add_argument("report", type=Path)
    parser.add_argument("--receiver", type=Path,
                        default=Path(r"D:\src\op-1\my repos\op1-sdk\tools\l1dump_rx.py"))
    args = parser.parse_args()
    offline = args.offline_l1.read_bytes()
    captured, capture_format = load_capture(args.capture, args.receiver)
    if len(captured) < len(offline):
        raise ValueError(f"Capture has {len(captured)} L1I bytes; need at least {len(offline)}")
    comparable = captured[:len(offline)]
    differences = diff_ranges(offline, comparable)
    report = {
        "offline_path": str(args.offline_l1.resolve()),
        "offline_size": len(offline),
        "offline_sha256": hashlib.sha256(offline).hexdigest(),
        "capture_path": str(args.capture.resolve()),
        "capture_format": capture_format,
        "capture_l1i_size": len(captured),
        "capture_l1i_sha256": hashlib.sha256(captured).hexdigest(),
        "compared_start": "0xffa00000",
        "compared_end": f"{0xFFA00000 + len(offline):#x}",
        "matching_bytes": len(offline) - sum(item["bytes"] for item in differences),
        "different_bytes": sum(item["bytes"] for item in differences),
        "difference_ranges": differences,
        "uncompared_tail_bytes": len(captured) - len(offline),
        "uncompared_tail_zero_bytes": captured[len(offline):].count(0),
        "limits": ["Differences can reflect runtime patches; the report does not assign their cause.",
                   "An emulator or raw L1I input has no capture framing or CRC provenance.",
                   "An emulator dump is not a physical-device capture."],
    }
    args.report.write_text(json.dumps(report, indent=2))
    print(json.dumps({key: value for key, value in report.items()
                      if key != "difference_ranges"}, indent=2))
    print("difference ranges", len(differences))


if __name__ == "__main__":
    main()
