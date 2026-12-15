"""Index a Blackfin objdump listing and SDRAM references to recovered R246 L1 code.

Usage: python research/r246-l1/r246-l1-index.py L1.bin L1.s SDRAM.bin OUTPUT.json
The output is analysis metadata, never firmware bytes or disassembly text.
"""

import argparse
import collections
import importlib.util
import json
import re
from pathlib import Path

BASE = 0xFFA00000
SDRAM_BASE = 0x01000000
ROW = re.compile(r"^([0-9a-f]{8}):\s*([0-9a-f ]+?)\s*(?:\t(.+))?$")
TARGET = re.compile(r"(?:0x)+([0-9a-f]{8})")


def parse_listing(path):
    rows = []
    for line in path.read_text().splitlines():
        match = ROW.match(line)
        if match:
            address = int(match[1], 16)
            raw = bytes.fromhex(match[2])
            operation = (match[3] or "").split("/*")[0].strip()
            rows.append((address, raw, operation))
    instructions = []
    continuations = 0
    for address, raw, operation in rows:
        if operation:
            instructions.append([address, raw, operation])
        else:
            if not instructions or "||" not in instructions[-1][2]:
                raise ValueError(f"Unpaired raw bytes at {address:#x}")
            previous = instructions[-1]
            if address != previous[0] + len(previous[1]):
                raise ValueError(f"Noncontiguous parallel instruction at {address:#x}")
            previous[1] += raw
            continuations += 1
    return instructions, continuations


def target_of(operation):
    match = TARGET.search(operation)
    return int(match[1], 16) if match else None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("l1_image", type=Path)
    parser.add_argument("listing", type=Path)
    parser.add_argument("sdram_image", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--markdown", type=Path,
                        help="write a derived candidate-function table (no firmware bytes)")
    parser.add_argument("--symmap", type=Path,
                        default=Path(r"D:\src\op-1\my repos\hundekraft-source\ext\kennel\synth_sdk\symmap.py"))
    parser.add_argument("--emulator-l1-dir", type=Path,
                        help="optional emulator dump with L1 data banks")
    args = parser.parse_args()
    code = args.l1_image.read_bytes()
    known_annotations = []
    if args.symmap.is_file():
        spec = importlib.util.spec_from_file_location("hundekraft_symmap", args.symmap)
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        known_annotations = [(address, name) for address, name in module.stock()
                             if BASE <= address < BASE + len(code)]
    labels = dict(known_annotations)
    instructions, continuations = parse_listing(args.listing)
    for address, raw, _ in instructions:
        if code[address - BASE:address - BASE + len(raw)] != raw:
            raise ValueError(f"Listing bytes differ from L1 image at {address:#x}")
    by_address = {address: (raw, operation) for address, raw, operation in instructions}
    if instructions[0][0] != BASE:
        raise ValueError("Unexpected L1 base address")
    direct_calls = []
    direct_jumps = []
    resolved_register_calls = []
    immediate_code_pointers = []
    prologues = []
    for position, (address, raw, operation) in enumerate(instructions):
        if operation.startswith("LINK "):
            prologues.append(address)
        if re.search(r"\bCALL (?:0x)+", operation):
            direct_calls.append((address, target_of(operation)))
        register_call = re.search(r"\bCALL \(P([0-5])\)", operation)
        if register_call and position >= 2:
            register = "P" + register_call[1]
            previous = instructions[position - 2:position]
            if (previous[0][0] + len(previous[0][1]) == previous[1][0] and
                    previous[1][0] + len(previous[1][1]) == address):
                halves = {}
                for _, _, prior_operation in previous:
                    match = re.fullmatch(rf"{register}\.([LH]) = 0x([0-9a-f]{{1,4}});", prior_operation)
                    if match:
                        halves[match[1]] = int(match[2], 16)
                if set(halves) == {"L", "H"}:
                    resolved_register_calls.append((address, (halves["H"] << 16) | halves["L"]))
        if re.search(r"\bJUMP(?:\.[SL])? (?:0x)+", operation):
            direct_jumps.append((address, target_of(operation)))
        if position:
            prior_address, prior_raw, prior_operation = instructions[position - 1]
            if prior_address + len(prior_raw) == address:
                halves = {}
                registers = set()
                for item in (prior_operation, operation):
                    match = re.fullmatch(r"P([0-5])\.([LH]) = 0x([0-9a-f]{1,4});", item)
                    if match:
                        registers.add(match[1])
                        halves[match[2]] = int(match[3], 16)
                if len(registers) == 1 and set(halves) == {"L", "H"}:
                    target = (halves["H"] << 16) | halves["L"]
                    if BASE <= target < BASE + len(code):
                        immediate_code_pointers.append((prior_address, target, "P" + registers.pop()))
    sdram = args.sdram_image.read_bytes()
    sdram_refs = []
    for offset in range(0, len(sdram) - 3, 4):
        target = int.from_bytes(sdram[offset:offset + 4], "little")
        if BASE <= target < BASE + len(code):
            sdram_refs.append((SDRAM_BASE + offset, target))
    l1_data_refs = []
    block_dir = args.l1_image.parent / "encrypted_callback_blocks"
    if block_dir.is_dir():
        for block_path in sorted(block_dir.glob("ldr_*_target_*.bin")):
            match = re.search(r"target_([0-9a-f]{8})\.bin$", block_path.name)
            if not match:
                continue
            block_base = int(match[1], 16)
            if block_base >= BASE:
                continue
            block = block_path.read_bytes()
            for offset in range(0, len(block) - 3):
                source = block_base + offset
                if source % 4:
                    continue
                target = int.from_bytes(block[offset:offset + 4], "little")
                if BASE <= target < BASE + len(code):
                    l1_data_refs.append((source, target, block_path.name))
    emulator_vector_refs = []
    if args.emulator_l1_dir:
        data_a = (args.emulator_l1_dir / "l1_data_a.bin").read_bytes()
        if len(data_a) != 0x8000:
            raise ValueError("Expected 32 KB emulator L1 data A")
        # Four contiguous dispatch-table slots observed in the running emulator.
        # Do not seed from the whole data bank: its stack contains return addresses.
        for source in range(0xFF802DEC, 0xFF802DFC, 4):
            target = int.from_bytes(data_a[source - 0xFF800000:
                                           source - 0xFF800000 + 4], "little")
            if not BASE <= target < BASE + len(code):
                raise ValueError(f"Emulator vector outside recovered L1 at {source:#x}")
            emulator_vector_refs.append((source, target))
    # Objdump abbreviates long zero runs as "..."; find all omitted spans.
    gaps = []
    for current, following in zip(instructions, instructions[1:]):
        end = current[0] + len(current[1])
        if following[0] > end:
            gaps.append((end, following[0]))
    end = instructions[-1][0] + len(instructions[-1][1])
    if end < BASE + len(code):
        gaps.append((end, BASE + len(code)))
    if any(any(code[a - BASE:b - BASE]) for a, b in gaps):
        raise ValueError("An omitted listing span contains nonzero bytes")
    anchors = collections.defaultdict(set)
    anchors[BASE].add("boot_entry")
    # Boot code at 0xFFA0003E..0xFFA00050 installs 0xFFA00094 and
    # 0xFFA092E0 as exception/interrupt entry addresses.
    anchors[0xFFA00094].add("boot_installed_interrupt_entry")
    anchors[0xFFA092E0].add("boot_installed_interrupt_entry")
    for address in prologues:
        anchors[address].add("LINK_prologue")
    for _, target in direct_calls:
        if BASE <= target < BASE + len(code):
            anchors[target].add("direct_call_target")
    for _, target in sdram_refs:
        anchors[target].add("SDRAM_pointer_target")
    for _, target, _ in l1_data_refs:
        anchors[target].add("decrypted_L1_data_pointer_target")
    for _, target in emulator_vector_refs:
        anchors[target].add("emulator_L1_dispatch_table_target")
    # At these two sites the immediate L1 address is stored as a callback
    # pointer, not merely loaded for a branch or vector return.
    anchors[0xFFA03E1A].add("stored_callback_pointer_at_0xFFA04024")
    anchors[0xFFA0A9C4].add("stored_callback_pointer_at_0xFFA0AAD4")
    # Conservative graph from known entries. Zero spans are NOP candidates;
    # include them as instructions so calls into zero-filled stubs are traceable.
    graph_instructions = dict(by_address)
    for lo, hi in gaps:
        for address in range(lo, hi, 2):
            graph_instructions[address] = (b"\x00\x00", "NOP; [zero span]")
    def walk(seeds):
        pending = [address for address in seeds if address in graph_instructions]
        visited = set()
        while pending:
            address = pending.pop()
            if address in visited or address not in graph_instructions:
                continue
            visited.add(address)
            raw, operation = graph_instructions[address]
            next_address = address + len(raw)
            if operation.startswith(("RTS;", "RTI;", "RTX;", "RTN;")):
                continue
            if "JUMP" in operation:
                target = target_of(operation)
                if target in graph_instructions:
                    pending.append(target)
                if operation.startswith("IF ") and next_address in graph_instructions:
                    pending.append(next_address)
                continue
            if next_address in graph_instructions:
                pending.append(next_address)
        return visited

    reachable = walk(anchors)
    post_terminal = set()
    for address, raw, operation in instructions:
        if (operation.startswith(("RTS;", "RTI;", "RTX;", "RTN;")) or
                re.match(r"^JUMP(?:\.[SL])? (?:\(|(?:0x)+)", operation)):
            candidate = address + len(raw)
            for _ in range(3):
                next_item = graph_instructions.get(candidate)
                if not next_item or not next_item[1].startswith("NOP;"):
                    break
                candidate += len(next_item[0])
            if candidate in graph_instructions:
                post_terminal.add(candidate)
    expanded_reachable = walk(set(anchors) | post_terminal)
    register_targets = dict(resolved_register_calls)
    heuristic_entries = sorted(address for address in post_terminal
                               if address not in reachable and address in graph_instructions)
    all_entry_boundaries = set(anchors) | set(heuristic_entries)

    def map_entry(entry, evidence, boundaries_to_stop):
        pending = [entry]
        body = set()
        boundaries = set()
        indirect_exits = set()
        while pending:
            address = pending.pop()
            if address in body or address not in graph_instructions:
                continue
            if address != entry and address in boundaries_to_stop:
                boundaries.add(address)
                continue
            body.add(address)
            raw, operation = graph_instructions[address]
            next_address = address + len(raw)
            if operation.startswith(("RTS;", "RTI;", "RTX;", "RTN;")):
                continue
            if "JUMP" in operation:
                target = target_of(operation)
                if target is None:
                    indirect_exits.add(address)
                elif target in graph_instructions:
                    pending.append(target)
                if operation.startswith("IF ") and next_address in graph_instructions:
                    pending.append(next_address)
                continue
            if next_address in graph_instructions:
                pending.append(next_address)
        call_sites = [(address, target_of(graph_instructions[address][1]))
                      for address in body if "CALL" in graph_instructions[address][1]]
        return {
            "entry": f"{entry:#x}", "evidence": sorted(evidence),
            "source_annotation": labels.get(entry),
            "instruction_starts": len(body),
            "bytes": sum(len(graph_instructions[a][0]) for a in body),
            "observed_end": f"{max(a + len(graph_instructions[a][0]) for a in body):#x}",
            "direct_calls": [{"site": f"{a:#x}", "target": f"{t:#x}"}
                             for a, t in sorted(call_sites) if t is not None],
            "resolved_register_calls": [
                {"site": f"{a:#x}", "target": f"{register_targets[a]:#x}"}
                for a, t in sorted(call_sites) if t is None and a in register_targets],
            "unresolved_indirect_call_sites": [
                f"{a:#x}" for a, t in sorted(call_sites)
                if t is None and a not in register_targets],
            "reaches_other_entry": [f"{a:#x}" for a in sorted(boundaries)],
            "indirect_jump_sites": [f"{a:#x}" for a in sorted(indirect_exits)],
        }

    function_candidates = [map_entry(entry, anchors[entry], all_entry_boundaries)
                           for entry in sorted(anchors) if entry in graph_instructions]
    heuristic_function_candidates = [
        map_entry(entry, {"post_terminal_heuristic"}, all_entry_boundaries)
        for entry in heuristic_entries]
    visited_bytes = set()
    for address in reachable:
        visited_bytes.update(range(address, address + len(graph_instructions[address][0])))
    unknown_spans = []
    cursor = BASE
    while cursor < BASE + len(code):
        if cursor in visited_bytes:
            cursor += 1
            continue
        start = cursor
        while cursor < BASE + len(code) and cursor not in visited_bytes:
            cursor += 1
        unknown_spans.append((start, cursor))
    expanded_bytes = set()
    for address in expanded_reachable:
        expanded_bytes.update(range(address, address + len(graph_instructions[address][0])))
    expanded_unknown_spans = []
    cursor = BASE
    while cursor < BASE + len(code):
        if cursor in expanded_bytes:
            cursor += 1
            continue
        start = cursor
        while cursor < BASE + len(code) and cursor not in expanded_bytes:
            cursor += 1
        expanded_unknown_spans.append((start, cursor))
    report = {
        "base": f"{BASE:#x}", "end": f"{BASE + len(code):#x}",
        "image_bytes": len(code), "decoded_instructions": len(instructions),
        "parallel_instruction_continuations": continuations,
        "listed_bytes": sum(len(raw) for _, raw, _ in instructions),
        "omitted_zero_spans": [{"start": f"{a:#x}", "end": f"{b:#x}",
                                "bytes": b - a} for a, b in gaps],
        "direct_calls": [{"site": f"{a:#x}", "target": f"{t:#x}"}
                         for a, t in direct_calls],
        "locally_resolved_register_calls": [
            {"site": f"{a:#x}", "target": f"{t:#x}",
             "method": "contiguous immediate Pn.L/Pn.H before CALL (Pn)"}
            for a, t in resolved_register_calls],
        "immediate_l1_code_pointers": [
            {"load_site": f"{a:#x}", "target": f"{t:#x}", "register": reg}
            for a, t, reg in immediate_code_pointers],
        "direct_jumps": [{"site": f"{a:#x}", "target": f"{t:#x}"}
                         for a, t in direct_jumps],
        "sdram_code_pointers": [{"source": f"{a:#x}", "target": f"{t:#x}"}
                                for a, t in sdram_refs],
        "decrypted_l1_data_code_pointers": [
            {"source": f"{a:#x}", "target": f"{t:#x}", "block_file": name}
            for a, t, name in l1_data_refs],
        "emulator_l1_dispatch_table_pointers": [
            {"source": f"{a:#x}", "target": f"{t:#x}"}
            for a, t in emulator_vector_refs],
        "entry_anchors": [{"address": f"{a:#x}",
                           "reasons": sorted(reasons),
                           "decoded": a in by_address,
                           "zero_span": any(lo <= a < hi for lo, hi in gaps)}
                          for a, reasons in sorted(anchors.items())],
        "source_annotations": [{"address": f"{a:#x}", "label": name,
                                "source": str(args.symmap)}
                               for a, name in known_annotations],
        "function_candidates": function_candidates,
        "heuristic_function_candidates": heuristic_function_candidates,
        "anchored_reachability": {
            "instruction_starts": len(reachable),
            "bytes": len(visited_bytes),
            "unreached_bytes": len(code) - len(visited_bytes),
            "unreached_spans": [{"start": f"{a:#x}", "end": f"{b:#x}",
                                 "bytes": b - a} for a, b in unknown_spans],
        },
        "post_terminal_heuristic": {
            "candidate_entries": [f"{address:#x}" for address in sorted(post_terminal)],
            "reachable_bytes_with_candidates": sum(len(graph_instructions[address][0])
                                                   for address in expanded_reachable),
            "unreached_spans": [{"start": f"{a:#x}", "end": f"{b:#x}",
                                 "bytes": b - a} for a, b in expanded_unknown_spans],
            "note": "These extra seeds follow returns or unconditional jumps; they are plausible code starts, not verified function entries.",
        },
        "limitations": [
            "LINK sites and pointer targets are candidate entries, not proof of function boundaries.",
            "The linear decoder can render inline data as plausible instructions.",
            "Indirect calls, jumps, and hardware-loop semantics need separate control-flow analysis.",
            "The SDRAM scan checks aligned literal words only; computed references are absent.",
            "Unreached bytes are unknown, not proven data; indirect and computed entries may reach them.",
            "Function candidate bodies stop at other anchors, so observed_end is not a proven function end.",
        ],
    }
    args.output.write_text(json.dumps(report, indent=2))
    if args.markdown:
        lines = [
            "# R246 L1 candidate function map",
            "",
            "Generated from the stock R246 offline L1 recovery, emulator dispatch-table evidence,",
            "and `research/r246-l1/r246-l1-index.py`.",
            "This is a complete listing of the **current evidence-backed entry candidates**,",
            "not proof that every function has been found or that each walk extent is a function end.",
            "See `research/r246-l1/r246-rea-capability-review.md` for firmware identity, methods, and limitations.",
            "",
            f"- L1 range: `{BASE:#x}..{BASE + len(code):#x}` ({len(code):,} bytes).",
            f"- Evidence-backed entry candidates: {len(anchors)}; direct CALL sites: {len(direct_calls)};",
            f"  locally resolved register CALL sites: {len(resolved_register_calls)}.",
            f"- SDRAM pointer words: {len(sdram_refs)}; decrypted L1-data pointer words: {len(l1_data_refs)}.",
            f"- Emulator L1 dispatch-table pointer words: {len(emulator_vector_refs)}.",
            f"- Anchored control-flow reachability: {len(visited_bytes):,} bytes;",
            f"  {len(code) - len(visited_bytes):,} bytes remain unclassified.",
            "",
            "| Entry | Source annotation | Evidence | Walk bytes | Walk extent | Direct / resolved / unresolved calls |",
            "| --- | --- | --- | ---: | --- | ---: |",
        ]
        for candidate in function_candidates:
            annotation = (candidate["source_annotation"] or "").replace("|", "\\|")
            counts = (f'{len(candidate["direct_calls"])} / '
                      f'{len(candidate["resolved_register_calls"])} / '
                      f'{len(candidate["unresolved_indirect_call_sites"])}')
            lines.append(f'| `{candidate["entry"]}` | {annotation} | '
                         f'{", ".join(candidate["evidence"])} | {candidate["bytes"]} | '
                         f'`{candidate["observed_end"]}` | {counts} |')
        lines += [
            "", "## Additional plausible entries", "",
            "These addresses follow returns or unconditional jumps and were not reached from the",
            "evidence-backed anchors. Their body walks are **heuristics**, not confirmed functions:", "",
            "| Entry | Walk bytes | Walk extent | Direct / resolved / unresolved calls |",
            "| --- | ---: | --- | ---: |",
        ]
        for candidate in heuristic_function_candidates:
            counts = (f'{len(candidate["direct_calls"])} / '
                      f'{len(candidate["resolved_register_calls"])} / '
                      f'{len(candidate["unresolved_indirect_call_sites"])}')
            lines.append(f'| `{candidate["entry"]}` | {candidate["bytes"]} | '
                         f'`{candidate["observed_end"]}` | {counts} |')
        lines += [
            "", "The machine-readable edge and span details are in",
            "`D:\\src\\op-1\\my repos\\OP1-r246\\r246_l1_index.json`. Indirect dispatch and runtime state can",
            "change this map; a physical hardware comparison has not been performed.", "",
        ]
        args.markdown.write_text("\n".join(lines))
    print(json.dumps({key: value for key, value in report.items()
                      if key in {"base", "end", "image_bytes", "decoded_instructions",
                                 "parallel_instruction_continuations", "listed_bytes",
                                 "omitted_zero_spans"}}, indent=2))
    print("direct calls", len(direct_calls), "unique targets", len(set(t for _, t in direct_calls)))
    print("locally resolved register calls", len(resolved_register_calls))
    print("immediate L1 code pointers", len(immediate_code_pointers))
    print("SDRAM pointers", len(sdram_refs), "unique targets", len(set(t for _, t in sdram_refs)))
    print("decrypted L1 data pointers", len(l1_data_refs),
          "unique targets", len(set(t for _, t, _ in l1_data_refs)))
    print("candidate entry anchors", len(anchors))
    print("source annotations", len(known_annotations))
    print("mapped candidate bodies", len(function_candidates))
    print("mapped heuristic bodies", len(heuristic_function_candidates))
    print("anchored reachable bytes", len(visited_bytes), "unreached", len(code) - len(visited_bytes))
    print("post-terminal candidates", len(post_terminal), "expanded reachable bytes",
          sum(len(graph_instructions[address][0]) for address in expanded_reachable))


if __name__ == "__main__":
    main()
