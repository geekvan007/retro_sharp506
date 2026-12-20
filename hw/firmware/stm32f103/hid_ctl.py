"""Retro 506 custom HID client. Requires the hidapi Python package."""
import argparse
from contextlib import contextmanager
import json
import struct


@contextmanager
def open_device(serial_number=None, loader=False):
    import hid
    name = "Retro 506 Loader" if loader else "Retro 506"
    devices = [d for d in hid.enumerate(0x1209, 2 if loader else 1)
               if d["usage_page"] == 0xff00 and d["usage"] == 1
               and d["product_string"] == name
               and (not serial_number or serial_number == d["serial_number"])]
    if len(devices) != 1:
        raise RuntimeError(f"Expected one {name}, found {len(devices)}. "
                           "Check the USB connection or specify --serial.")
    dev = hid.device()
    dev.open_path(devices[0]["path"])
    try:
        yield dev
    finally:
        dev.close()


def exchange(dev, payload):
    if not 0 < len(payload) <= 64:
        raise ValueError("Expected 1..64 bytes")
    if dev.write(b"\0" + payload.ljust(64, b"\0")) != 65:
        raise IOError("Incomplete HID write")
    data = bytes(dev.read(64, 2500))
    if len(data) != 64:
        raise IOError("Missing or incomplete HID reply")
    return data


def command(dev, text):
    if not text.isascii() or not text.isprintable() or not 0 < len(text) < 40:
        raise ValueError("Expected one printable ASCII command, 1..39 characters")
    return exchange(dev, text.encode("ascii")).rstrip(b"\0\r\n").decode("ascii")


def snapshot(dev):
    data = bytes(dev.get_feature_report(0, 33))
    if len(data) != 33 or data[:2] != b"\0\1":
        raise IOError("Unexpected feature report")
    r = data[1:]
    flags = r[1]
    return dict(mode="MENU" if flags & 64 else "CLOCK" if flags & 1 else "CALC",
                sync_requested=bool(flags & 128), rom=bool(flags & 2),
                rtc=bool(flags & 4), low=bool(flags & 8), switch=int(bool(flags & 16)),
                keypad=bool(flags & 32), battery_mv=int.from_bytes(r[2:4], "little"),
                brightness=r[4], num_lock=bool(r[5] & 1),
                caps_lock=bool(r[5] & 2), scroll_lock=bool(r[5] & 4),
                time="%02d:%02d:%02d" % tuple(r[6:9]) if flags & 4 else None,
                keys="".join(f"{b:X}" for b in r[9:19]), display=r[19:32].hex(" "))


def info(dev):
    r = exchange(dev, b"\xa5\x01")
    if r[:3] != b"Z\x01\0" or r[3] > 1 or r[32:40] != b"R506HID2":
        raise IOError("Unexpected update protocol")
    version, crc, size, flags, base, limit = struct.unpack_from("<6I", r, 8)
    return dict(loader=bool(r[3]), valid=bool(flags & 1),
                version=".".join(str(version >> s & 255) for s in (16, 8, 0)) if flags & 1 else None,
                crc32=f"{crc:08X}" if flags & 1 else None, size=size if flags & 1 else None,
                base=f"{base:08X}", limit=limit, rom=None if r[3] else bool(flags & 8),
                updating=bool(flags & 2))


RAM_BASE = 0x20001000
RAM_BYTES = 14 * 1024


def ram_image(raw):
    """Validate a linked SRAM binary before talking to the board."""
    image = raw + bytes(-len(raw) % 4)
    if not 68 <= len(raw) <= RAM_BYTES:
        raise ValueError("RAM program must fit in 14 KiB")
    stack, entry = struct.unpack_from("<II", image)
    if stack != 0x20005000 or not entry & 1 or not RAM_BASE + 64 <= entry < RAM_BASE + len(raw):
        raise ValueError("Use ram.ld with a Thumb reset vector and MSP at 0x20005000")
    return image


def run_ram(dev, raw):
    from zlib import crc32
    image = ram_image(raw)
    crc = crc32(image)
    state = info(dev)
    if state["loader"] or not state["valid"] or tuple(map(int, state["version"].split("."))) < (1, 2, 15):
        raise ValueError("Connect the Retro 506 application running v1.2.15 or later")

    def request(op, offset, data, expected, flag):
        result = exchange(dev, struct.pack("<4BI", 0xa5, op, len(data), 0, offset) + data)
        if (result[:2] != bytes([0x5a, op]) or result[3] or result[32:40] != b"R506HID2"
                or result[2] or struct.unpack_from("<I", result, 4)[0] != expected
                or result[20] & 7 != flag):
            raise IOError(f"RAM command {op} rejected or unexpected reply at {offset}, status {result[2]}")

    request(16, 0, struct.pack("<8sIII", b"R506RAM1", RAM_BASE, len(image), crc), 0, 3)
    try:
        for offset in range(0, len(image), 56):
            block = image[offset:offset + 56]
            request(17, offset, block, offset + len(block), 3)
    except (OSError, KeyboardInterrupt):
        try:
            request(19, 0, b"", 0, 1)
        except OSError:
            pass
        raise
    request(18, len(image), struct.pack("<I", crc), len(image), 5)
    return dict(verified=True, start_requested=True, size=len(image), crc32=f"{crc:08X}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--serial", help="Select a board by its USB serial")
    parser.add_argument("--loader", action="store_true", help="read recovery loader INFO")
    parser.add_argument("--ram-run", type=argparse.FileType("rb"),
                        help="Run a trusted local .bin built with ram.ld, disconnecting USB until reset")
    parser.add_argument("words", nargs="*", help="STATUS (default), SNAPSHOT, INFO or a device command")
    args = parser.parse_args()
    if args.ram_run:
        if args.loader or args.words:
            parser.error("--ram-run takes a local image and optional --serial only")
        with args.ram_run as f:
            raw = f.read(RAM_BYTES + 1)
        ram_image(raw)
        with open_device(args.serial) as dev:
            print(json.dumps(run_ram(dev, raw), indent=2))
        return
    text = " ".join(args.words).upper() or ("INFO" if args.loader else "STATUS")
    if args.loader and text != "INFO":
        parser.error("--loader only supports INFO")
    with open_device(args.serial, args.loader) as dev:
        if text in ("INFO", "SNAPSHOT"):
            print(json.dumps(info(dev) if text == "INFO" else snapshot(dev), indent=2))
        else:
            reply = command(dev, text)
            print(reply)
            if reply == "ERR":
                raise SystemExit(1)


if __name__ == "__main__":
    main()
