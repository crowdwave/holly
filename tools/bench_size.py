#!/usr/bin/env python3
"""ROM/RAM accounting for the Cortex-M4F build.

usage: python3 tools/bench_size.py build/holly_arm.elf build/arm.map build/arm.size [--limit BYTES] [--profile NAME]

ROM_total = .text + .rodata + .data (load image) of the engine objects plus
any libgcc helpers they pull in.  The harness object (arm_stub.c) is listed
but excluded.  RAM = .data + .bss (+ the stack the linker script reserves).
Exit status 1 if --limit is given and the engine ROM exceeds it.
"""
import re, sys, subprocess, os

OBJDUMP = os.environ.get("ARMOBJDUMP", "arm-none-eabi-objdump")
NM = os.environ.get("ARMNM", "arm-none-eabi-nm")


def parse_map(path):
    """Returns {object: {section: bytes}} from a GNU ld map file."""
    per_obj = {}
    cur_sec = None
    with open(path) as f:
        lines = f.read().split("\n")
    # entries look like:
    #  .text.foo      0x08000123       0x4c src/synth.c.o   (possibly split over two lines)
    i = 0
    pat = re.compile(r"^\s(\.[A-Za-z_.]*\S*)?\s*(0x[0-9a-f]+)\s+(0x[0-9a-f]+)\s+(\S+)$")
    while i < len(lines):
        line = lines[i]
        m = re.match(r"^(\.[a-zA-Z_]+)\s", line)
        if m and not line.startswith(" "):
            cur_sec = m.group(1)
        if line.startswith(" ") and cur_sec:
            l = line
            if re.match(r"^\s\S+$", line) and i + 1 < len(lines):
                l = line + lines[i + 1]
                i += 1
            m2 = pat.match(l)
            if m2:
                size = int(m2.group(3), 16)
                obj = m2.group(4)
                if size and not obj.startswith("0x"):
                    per_obj.setdefault(obj, {}).setdefault(cur_sec, 0)
                    per_obj[obj][cur_sec] += size
        i += 1
    return per_obj


def main():
    elf, mapfile, sizefile = sys.argv[1:4]
    limit = None
    profile = "quality64"
    args = sys.argv[4:]
    while args:
        a = args.pop(0)
        if a == "--limit":
            limit = int(args.pop(0))
        elif a == "--profile":
            profile = args.pop(0)
    per_obj = parse_map(mapfile)
    rom_engine = ram_engine = rom_stub = 0
    print(f"profile: {profile}")
    if any("ltrans" in o for o in per_obj):
        print("(linked with LTO: engine objects are merged into one ltrans object; the harness is separate)")
    print(f"{'object':<40} {'text+rodata':>12} {'data':>8} {'bss':>8}")
    rows = []
    for obj, secs in sorted(per_obj.items()):
        text = secs.get(".text", 0) + secs.get(".isr_vector", 0) + secs.get(".ARM.exidx", 0)
        data = secs.get(".data", 0)
        bss = secs.get(".bss", 0) + secs.get(".stack", 0)
        name = os.path.basename(obj).replace("/", "")
        is_stub = "arm_stub" in obj
        rows.append((name, text, data, bss))
        if is_stub:
            rom_stub += text + data
        else:
            rom_engine += text + data
            ram_engine += data + bss
    for name, text, data, bss in rows:
        print(f"{name:<40} {text:>12} {data:>8} {bss:>8}")
    print()
    with open(sizefile) as f:
        print(f.read().strip())
    print()
    print(f"engine ROM (text+rodata+data, excluding harness): {rom_engine} bytes")
    print(f"harness ROM (arm_stub, excluded):                 {rom_stub} bytes")
    print(f"engine RAM (data+bss, excluding harness/stack):   {ram_engine} bytes")
    sz = os.path.getsize(elf)
    print(f"ELF file size (unstripped, secondary metric):      {sz} bytes")
    if limit is not None:
        print(f"limit for {profile}: {limit} bytes -> {'OK' if rom_engine <= limit else 'EXCEEDED by %d' % (rom_engine - limit)}")
        if rom_engine > limit:
            sys.exit(1)


if __name__ == "__main__":
    main()
