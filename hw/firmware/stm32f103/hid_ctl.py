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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--serial", help="Select a board by its USB serial")
    parser.add_argument("--loader", action="store_true", help="read recovery loader INFO")
    parser.add_argument("words", nargs="*", help="STATUS (default), SNAPSHOT, INFO or a device command")
    args = parser.parse_args()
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
