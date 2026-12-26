"""Build the bare-metal STM32F103C8 firmware, with an optional user-supplied ROM."""
import argparse
import hashlib
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
from zlib import crc32

here = Path(__file__).resolve().parent
sim = here.parents[2] / "simulator"
sha = "afa5ba0931ead4895b81ab1a44c3ffa4109e415b9602f82eb6c633b10a0e368d"
LOADER = 3 * 1024
BASE = 0x08000000 + LOADER
FLASH_SIZE = 64 * 1024
LIMIT = FLASH_SIZE - LOADER


def package(raw, version):
    """Store metadata in the four reserved Cortex-M3 vectors 7..10."""
    data = bytearray(raw)
    data.extend(b"\xff" * (-len(data) % 4))
    if not 68 <= len(data) <= LIMIT:
        raise ValueError(f"Application must fit in {LIMIT} bytes")
    sp, pc = struct.unpack_from("<II", data)
    if (not 0x20000000 < sp <= 0x20005000 or sp % 8 or not pc & 1
            or not BASE + 64 <= pc < BASE + len(data)):
        raise ValueError(f"Invalid application vectors for 0x{BASE:08x}")
    if any(v not in (0, 0xffffffff) for v in struct.unpack_from("<4I", data, 28)):
        raise ValueError("Vector words 7..10 must be reserved for loader metadata")
    struct.pack_into("<II", data, 28, len(data), version)
    crc = crc32(data[44:], crc32(data[:36]))
    struct.pack_into("<I4s", data, 36, crc, b"R506")
    fields = struct.pack("<8s4I", b"R506HID2", BASE, len(data), version, crc)
    return fields + struct.pack("<I", crc32(fields)) + data


def embedded_core(folder):
    # Keep simulator sources intact. Omit file I/O and the desktop trace buffer.
    src = (sim / "li3301a_core.h").read_text(encoding="utf-8")

    def replace_section(a, b, text=""):
        nonlocal src
        i = src.index(a)
        src = src[:i] + text + src[src.index(b, i):]

    replace_section("#include <stdio.h>", '#include "li3301a_hw_tables.h"',
                    """#include <stddef.h>
extern void *memset(void *, int, size_t);
extern void *memcpy(void *, const void *, size_t);
""")
    replace_section("static uint8_t  LI3301A_ROM", "static const uint8_t LI3301A_GLYPHS",
                    """#ifdef HOST_TEST
static uint8_t LI3301A_ROM[32][128];
#else
extern const uint8_t LI3301A_ROM[32][128];
#endif
""")
    replace_section("static inline void li3301a_disasm", "typedef struct {\n    /* ROM PC")
    replace_section("    rom_hist_t hist", "} li3301a_machine_t;")
    replace_section("static inline void li3301a_push_hist", "static inline bool li3301a_ram_populated")
    src = src.replace("    li3301a_push_hist(m, sr, sc, w, en);", "")
    (folder / "core.h").write_text(src, encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path)
    parser.add_argument("--out", type=Path, default=here / "build")
    parser.add_argument("--test", action="store_true", help="also run native simulation tests")
    parser.add_argument("--usb-trace", action="store_true", help="save first three EP0 enumeration summaries in RAM")
    parser.add_argument("--version", default="1.2.6", help="firmware major.minor.patch, each 0..255. 1.2.8 adds a 10 s final retry, 1.2.9 adds USB logs, 1.2.10 adds calculator idle clock scaling, 1.2.11 adds separate auto-off timers, 1.2.12 preserves the calculator on ON wake, 1.2.13 checks ON before wake, 1.2.14 filters idle timer inputs, 1.2.15 adds Flash settings, key tones, automatic PC mode and RAM execution, 1.2.16 keeps the clock visible during automatic PC mode, 1.2.17 adds lock indicators and media controls, 1.2.18 swaps the two volume keys, 1.2.19 saves calculator state across power cycles, 1.2.20 filters standby inputs and reports idle blockers, 1.2.21 checks PB5 and verifies the ON column before wake, 1.2.22 releases the D+ pull-up to check for cable removal")
    parser.add_argument("--pack", type=Path, help="package a custom application linked for the loader")
    args = parser.parse_args()
    parts = args.version.split(".")
    if len(parts) != 3 or not all(p.isdecimal() and int(p) <= 255 for p in parts):
        parser.error("Expected major.minor.patch, each 0..255")
    version = int.from_bytes(bytes(map(int, parts)), "big")
    out = args.out.resolve()
    # Preserve published diagnostic images and paired controller inputs.
    calc_power = version >= 0x01020a and not args.pack
    segments = (version == 0x010209 or calc_power) and not args.pack
    long_retry = (version == 0x010208 or segments) and not args.pack
    if long_retry:
        args.usb_trace = True
    if args.usb_trace:
        if args.pack:
            parser.error("USB trace requires building from source")
        if out == (here / "build").resolve():
            if calc_power:
                out = out / ("power-" + args.version.replace(".", ""))
            else:
                out = out / ("usb-129" if segments else "usb-128" if long_retry else "usb-trace")
    out.mkdir(parents=True, exist_ok=True)
    update = out / "retro506.r506"
    if args.pack:
        if args.rom or args.test:
            parser.error("--pack accepts a complete application without --rom or --test")
        update.write_bytes(package(args.pack.read_bytes(), version))
        print(update)
        return
    rom = args.rom.read_bytes() if args.rom else None
    if rom is not None and (len(rom) != 4096 or hashlib.sha256(rom).hexdigest() != sha):
        parser.error("Expected the 4096-byte LI3301A image documented in README.md")
    gcc = shutil.which("arm-none-eabi-gcc")
    compiler = [gcc] if gcc else ["clang", "--target=arm-none-eabi", "-fuse-ld=lld"]
    prefix = "arm-none-eabi-" if gcc else "llvm-"
    binary = out / ("calculator.bin" if rom else "clock.bin")
    with tempfile.TemporaryDirectory() as temp:
        folder = Path(temp)
        embedded_core(folder)
        includes = [f"-DAPP_BASE={BASE}u", "-I", str(sim), "-I", str(folder)]
        if args.usb_trace:
            includes.append("-DUSB_ENUM_TRACE")
        if long_retry:
            includes.append("-DUSB_LONG_FINAL_RETRY")
        if segments:
            includes.append("-DUSB_SEGMENT_TRACE")
        if calc_power:
            includes.append("-DCALC_DYNAMIC_CLOCK")
        if version >= 0x01020b:
            includes.append("-DUSER_AUTO_OFF")
        if version >= 0x01020c:
            includes.append("-DKEEP_WAKE_RESULT")
        if version >= 0x01020d:
            includes.append("-DVERIFY_ON_WAKE")
        if version >= 0x01020e:
            includes.append("-DIDLE_MONITOR")
        if version >= 0x01020f:
            includes.extend(["-DFLASH_PREFS", "-DRAM_EXEC"])
        if version >= 0x010210:
            includes.append("-DCLOCK_PC_DISPLAY")
        if version >= 0x010211:
            includes.append("-DPC_MEDIA")
        if version == 0x010211:
            includes.append("-DLEGACY_VOLUME_KEYS")
        if version >= 0x010213:
            includes.append("-DCALC_STATE")
        if version >= 0x010214:
            includes.append("-DIDLE_GUARD")
        if version in (0x010215, 0x010216):
            includes.extend(["-DVBUS_PROBE", "-DSTRICT_WAKE"])
        if version == 0x010216:
            includes.append("-DUSB_POWER_CHECK")
        if args.test:
            test = folder / "test.exe"
            subprocess.run(["gcc", "-std=c11", "-O2", *includes, "test.c", "-o", test],
                           cwd=here, check=True)
            subprocess.run([test, args.rom.resolve()] if rom else [test], check=True)
            ep0 = folder / "test_ep0.exe"
            subprocess.run(["gcc", "-std=c11", "-O2", *includes, "test_ep0.c", "-o", ep0],
                           cwd=here, check=True)
            subprocess.run([ep0], check=True)

        def compile_image(name, base=None):
            elf = out / (name + ".elf")
            target = (["-Wl,-T,boot.ld", "boot.c"] if base is None else
                      [f"-Wl,--defsym,STATE_BYTES={2048 if version >= 0x010213 else 0}", "-Wl,-T,f103.ld", "main.c"])
            subprocess.run([*compiler, "-mcpu=cortex-m3", "-mthumb", "-ffreestanding",
                            "-fno-builtin", "-nostdlib", "-std=c11",
                            "-Os" if gcc or base else "-Oz", *includes,
                            f"-Wl,--defsym,APP_START={BASE}", "-Wall", "-Wextra",
                            "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
                            *target, "-o", elf], cwd=here, check=True)
            subprocess.run([prefix + "size", elf], check=True)
            path = folder / name
            subprocess.run([prefix + "objcopy", "-O", "binary", elf, path], check=True)
            return path.read_bytes()

        if version >= 0x01020f:
            demo = out / "ram-demo.elf"
            subprocess.run([*compiler, "-mcpu=cortex-m3", "-mthumb", "-ffreestanding",
                            "-nostdlib", "-Os", "-Wall", "-Wextra", "-Wl,-T,ram.ld",
                            "ram_demo.c", "-o", demo], cwd=here, check=True)
            subprocess.run([prefix + "objcopy", "-O", "binary", demo, out / "ram-demo.bin"],
                           check=True)
        boot = compile_image("boot")
        if len(boot) > LOADER:
            raise ValueError("Loader exceeds reserved pages")
        (out / "boot.bin").write_bytes(boot)
        app = package(compile_image("retro506", BASE), version)
        if len(app) - 28 > LIMIT - 4096:
            raise ValueError("Application overlaps calculator ROM")
        if version >= 0x01020f and len(app) - 28 > LIMIT - 4096 - 2048:
            raise ValueError("Application overlaps two settings pages")
        if version >= 0x010213 and len(app) - 28 > LIMIT - 8192:
            raise ValueError("Application overlaps calculator state pages")
        # Web upgrades touch only pages in the new application. The clock
        # and calculator use the same application, with optional ROM via SWD.
        update.write_bytes(app)
        binary.write_bytes(boot.ljust(LOADER, b"\xff")
                           + app[28:].ljust(LIMIT - 4096, b"\xff")
                           + (rom or b"\xff" * 4096))
    print(f"Loader {len(boot)}/{LOADER}, application {len(app)-28}/{LIMIT} (4096 for ROM)")
    print(binary)
    print(update)


if __name__ == "__main__":
    main()
