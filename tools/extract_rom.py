#!/usr/bin/env python3
"""
extract_rom.py - Extract PC-1500 system ROM from pc-1500a emulator DLLs

The pc-1500a emulator (by Christophe Ambroziak) embeds PC-1500 ROM images
inside Windows DLLs: PC1500.dll, PC1500a.dll, PC2.dll — one per model.

DLL Layout (PE format):
  .text  (0x1000)  Code — contains model-specific ROM patches
  .rdata (0x5000)  Read-only data
  .data  (0x6000)  ROM data — base ROM at offset +0x10 from section start
                   3 copies of 16KB system ROM (PC1500/PC1500a) or 2 (PC2)
  .rsrc  (0x13000) Resources — calculator skin bitmaps
  .reloc           Relocations

The base ROM in .data is the same across all three DLLs. The model-specific
differences (PC-1500 vs PC-1500A vs PC-2) are applied as runtime patches
by the DLL's .text section code.

Usage:
  python3 extract_rom.py <dll_file> [output.bin]
  python3 extract_rom.py --all <rom_dir>     # Extract from all DLLs in dir
  python3 extract_rom.py --compare <dir>     # Compare DLL ROMs & show info
"""

import sys
import os
import struct
import hashlib

ROM_SIZE = 16384      # 16KB system ROM
ROM_OFFSET = 0x6010   # Offset of ROM data in the DLL (data section + 0x10)

def read_dll(filepath):
    """Read a DLL file and return its contents."""
    with open(filepath, 'rb') as f:
        return f.read()

def parse_pe_sections(data):
    """Parse PE sections from a DLL/EXE file."""
    if data[:2] != b'MZ':
        return None
    pe_off = struct.unpack_from('<I', data, 0x3C)[0]
    if data[pe_off:pe_off+4] != b'PE\x00\x00':
        return None
    num_sections = struct.unpack_from('<H', data, pe_off + 6)[0]
    opt_hdr_size = struct.unpack_from('<H', data, pe_off + 20)[0]
    sec_off = pe_off + 24 + opt_hdr_size
    sections = []
    for i in range(num_sections):
        s = sec_off + i * 40
        name = data[s:s+8].rstrip(b'\x00').decode('ascii', errors='replace')
        vsize = struct.unpack_from('<I', data, s + 8)[0]
        vaddr = struct.unpack_from('<I', data, s + 12)[0]
        rawsize = struct.unpack_from('<I', data, s + 16)[0]
        rawoff = struct.unpack_from('<I', data, s + 20)[0]
        sections.append({
            'name': name, 'vaddr': vaddr, 'vsize': vsize,
            'rawoff': rawoff, 'rawsize': rawsize
        })
    return sections

def find_rom_in_dll(data):
    """Find the 16KB system ROM inside a DLL.

    Strategy:
    1. Parse PE sections and find .data section
    2. Search .data for a 16KB block with valid LH5801 reset vector
    3. Validate by checking interrupt vector table at FFF8-FFFF

    Returns: list of (offset, rom_bytes, info_dict) tuples
    """
    results = []

    sections = parse_pe_sections(data)
    if sections is None:
        # Not a PE file — do a brute-force scan
        return scan_for_rom(data)

    # Look in .data section first (where the ROM is known to be)
    data_sec = next((s for s in sections if s['name'] == '.data'), None)
    if data_sec is None:
        return scan_for_rom(data)

    sec_start = data_sec['rawoff']
    sec_end = sec_start + data_sec['rawsize']

    # Strategy: search for known PC-1500 ROM signatures first,
    # then fall back to vector-based scanning.
    #
    # Known signature: All PC-1500 system ROMs begin with 0x55 (LDI)
    # at address C000, followed by LH5801 code. The first instruction
    # is typically a setup sequence starting with FD prefix.
    seen_roms = set()

    # First pass: look for 0x55 followed by non-zero LH5801 code
    for offset in range(sec_start, sec_end - ROM_SIZE + 1):
        if data[offset] != 0x55:
            continue
        # Quick pre-check: the byte before should be 0x00 or we're at section start
        # (ROM is preceded by padding in .data section)
        if offset > sec_start and data[offset - 1] not in (0x00, 0xFF):
            continue

        rom = data[offset:offset + ROM_SIZE]
        if len(rom) < ROM_SIZE:
            break

        info = validate_rom(rom)
        if info['valid']:
            rom_hash = hashlib.md5(rom).hexdigest()
            if rom_hash not in seen_roms:
                seen_roms.add(rom_hash)
                results.append((offset, rom, info))

    # Second pass: scan at 16-byte alignment for non-0x55 ROMs
    if not results:
        for offset in range(sec_start, sec_end - ROM_SIZE + 1, 16):
            rom = data[offset:offset + ROM_SIZE]
            if len(rom) < ROM_SIZE:
                break
            info = validate_rom(rom)
            if info['valid']:
                rom_hash = hashlib.md5(rom).hexdigest()
                if rom_hash not in seen_roms:
                    seen_roms.add(rom_hash)
                    results.append((offset, rom, info))

    # If nothing found in .data, do a broader scan
    if not results:
        return scan_for_rom(data)

    return results

def scan_for_rom(data):
    """Brute-force scan for ROM images at 16-byte aligned offsets."""
    results = []
    seen = set()
    for offset in range(0, len(data) - ROM_SIZE + 1, 16):
        rom = data[offset:offset + ROM_SIZE]
        info = validate_rom(rom)
        if info['score'] >= 30:
            h = hashlib.md5(rom).hexdigest()
            if h not in seen:
                seen.add(h)
                results.append((offset, rom, info))
    return results

def validate_rom(rom):
    """Validate a 16KB block as a PC-1500 system ROM.

    Checks:
    - Reset vector (FFFE-FFFF) points to C000-FFFF range
    - NMI vector (FFFC-FFFD) points to C000-FFFF range
    - MI vector (FFFA-FFFB) points to C000-FFFF range
    - Timer vector (FFF8-FFF9) points to C000-FFFF range
    - Code entropy (not all 0x00 or 0xFF)
    - Valid LH5801 opcodes at reset entry point
    """
    if len(rom) < ROM_SIZE:
        return {'valid': False, 'score': 0}

    score = 0
    info = {}

    # Interrupt vectors at end of ROM
    vectors = {
        'timer': (rom[0x3FF8] << 8) | rom[0x3FF9],
        'mi':    (rom[0x3FFA] << 8) | rom[0x3FFB],
        'nmi':   (rom[0x3FFC] << 8) | rom[0x3FFD],
        'reset': (rom[0x3FFE] << 8) | rom[0x3FFF],
    }
    info['vectors'] = vectors

    # Reject if all vectors are the same (debug fill like 0xCCCC)
    unique_vectors = len(set(vectors.values()))
    if unique_vectors <= 1:
        return {'valid': False, 'score': 0, 'vectors': vectors,
                'entropy': 0, 'md5': hashlib.md5(rom).hexdigest()}

    # Reject if first 16 bytes are all zero (misaligned match)
    if all(b == 0 for b in rom[:16]):
        return {'valid': False, 'score': 0, 'vectors': vectors,
                'entropy': 0, 'md5': hashlib.md5(rom).hexdigest()}

    for name, vec in vectors.items():
        if 0xC000 <= vec <= 0xFFFF:
            score += 8 if name == 'reset' else 5

    # Entropy check
    unique_bytes = len(set(rom[:4096]))
    info['entropy'] = unique_bytes
    if unique_bytes > 100:
        score += 5

    # Check code at reset entry point
    reset_offset = vectors['reset'] - 0xC000
    if 0 <= reset_offset < ROM_SIZE - 4:
        entry_bytes = rom[reset_offset:reset_offset + 4]
        info['entry_bytes'] = entry_bytes.hex()
        # Common LH5801 first instructions
        if entry_bytes[0] in (0x05, 0x08, 0xFD, 0x3A, 0xBA, 0x48, 0x38):
            score += 5

    info['score'] = score
    # Require all 4 vectors in C000-FFFF range (23 pts) + entropy (5 pts) = 28 min
    info['valid'] = score >= 28
    info['md5'] = hashlib.md5(rom).hexdigest()

    return info

def extract_rom(filepath, output=None):
    """Extract ROM from a DLL file."""
    print(f"Reading: {filepath}")
    data = read_dll(filepath)
    print(f"  File size: {len(data)} bytes")

    sections = parse_pe_sections(data)
    if sections:
        print("  PE sections:")
        for s in sections:
            print(f"    {s['name']:8s} raw=0x{s['rawoff']:06X} "
                  f"size=0x{s['rawsize']:06X} vaddr=0x{s['vaddr']:06X}")

    results = find_rom_in_dll(data)

    if not results:
        print("  ERROR: No valid ROM image found!")
        return None

    print(f"\n  Found {len(results)} unique ROM image(s):")
    for i, (offset, rom, info) in enumerate(results):
        v = info['vectors']
        print(f"    [{i}] offset=0x{offset:06X} score={info['score']}")
        print(f"        reset=0x{v['reset']:04X} nmi=0x{v['nmi']:04X} "
              f"mi=0x{v['mi']:04X} timer=0x{v['timer']:04X}")
        print(f"        md5={info['md5']} entropy={info['entropy']}")
        print(f"        first 16 bytes: {rom[:16].hex()}")

    # Use the first (highest-scoring) result
    best_offset, best_rom, best_info = results[0]

    if output is None:
        base = os.path.splitext(os.path.basename(filepath))[0]
        output = f"{base}_rom.bin"

    with open(output, 'wb') as f:
        f.write(best_rom)

    print(f"\n  Extracted 16KB ROM to: {output}")
    return best_rom

def compare_dlls(directory):
    """Compare ROM images across all DLLs in a directory."""
    dll_files = [f for f in os.listdir(directory)
                 if f.lower().endswith(('.dll', '.exe'))]

    roms = {}
    for dll in sorted(dll_files):
        path = os.path.join(directory, dll)
        data = read_dll(path)
        results = find_rom_in_dll(data)
        if results:
            roms[dll] = results[0]  # (offset, rom_bytes, info)

    print(f"\nComparison of {len(roms)} files with ROM data:")
    print("-" * 70)

    names = list(roms.keys())
    for i, name in enumerate(names):
        offset, rom, info = roms[name]
        v = info['vectors']
        print(f"  {name:20s} offset=0x{offset:06X} reset=0x{v['reset']:04X} "
              f"md5={info['md5'][:12]}...")

    print("\nPairwise differences:")
    for i in range(len(names)):
        for j in range(i + 1, len(names)):
            rom_a = roms[names[i]][1]
            rom_b = roms[names[j]][1]
            diffs = sum(1 for a, b in zip(rom_a, rom_b) if a != b)
            print(f"  {names[i]} vs {names[j]}: {diffs} byte differences")

def main():
    if len(sys.argv) < 2:
        print(__doc__)
        sys.exit(1)

    if sys.argv[1] == '--compare':
        if len(sys.argv) < 3:
            print("Usage: extract_rom.py --compare <directory>")
            sys.exit(1)
        compare_dlls(sys.argv[2])

    elif sys.argv[1] == '--all':
        if len(sys.argv) < 3:
            print("Usage: extract_rom.py --all <directory>")
            sys.exit(1)
        directory = sys.argv[2]
        for f in sorted(os.listdir(directory)):
            if f.lower().endswith('.dll'):
                path = os.path.join(directory, f)
                outname = os.path.splitext(f)[0] + '_system_rom.bin'
                outpath = os.path.join(directory, outname)
                print("=" * 60)
                extract_rom(path, outpath)
                print()

    else:
        filepath = sys.argv[1]
        output = sys.argv[2] if len(sys.argv) >= 3 else None
        extract_rom(filepath, output)

if __name__ == '__main__':
    main()
