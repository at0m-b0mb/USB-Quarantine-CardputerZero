#!/usr/bin/env python3
"""A made-up /sys/bus/usb/devices tree, for the screenshots and the flow tests.

  fixture.py base   DIR            a controller, the Cardputer's hub and network chip
  fixture.py empty  DIR            a controller with nothing on it (USB-SW on USB)
  fixture.py add    DIR PORT KIND  plug something in (kinds: see KINDS)
  fixture.py remove DIR PORT       unplug it

Every device here is invented. The bytes are the same shape a real device
sends, built the way app/src/core/desc_build.h builds them.
"""
import os
import shutil
import sys

STORAGE = (0x08, 0x06, 0x50, [(0x81, 2, 512, 0), (0x02, 2, 512, 0)], 0)
KEYBOARD = (0x03, 0x01, 0x01, [(0x83, 3, 8, 10)], 63)
PLAIN_HID = (0x03, 0x00, 0x00, [(0x83, 3, 64, 1)], 34)
RNDIS = (0xEF, 0x04, 0x01, [(0x85, 3, 8, 9)], 0)
CDC_DATA = (0x0A, 0x00, 0x00, [(0x86, 2, 512, 0), (0x07, 2, 512, 0)], 0)
HUB = (0x09, 0x00, 0x00, [(0x81, 3, 1, 12)], 0)
VENDOR = (0xFF, 0x00, 0x00, [(0x88, 2, 512, 0)], 0)
ETHERNET = (0xFF, 0xFF, 0x00, [(0x81, 2, 512, 0), (0x02, 2, 512, 0), (0x83, 3, 8, 11)], 0)


def device(vid, pid, ifaces, device_class=0, max_power=50):
    cfg = bytearray([9, 2, 0, 0, len(ifaces), 1, 0, 0x80, max_power])
    for number, (cls, sub, proto, eps, hid_len) in enumerate(ifaces):
        cfg += bytes([9, 4, number, 0, len(eps), cls, sub, proto, 0])
        if hid_len:
            cfg += bytes([9, 0x21, 0x11, 0x01, 0, 1, 0x22, hid_len & 0xFF, hid_len >> 8])
        for addr, attr, size, interval in eps:
            cfg += bytes([7, 5, addr, attr, size & 0xFF, size >> 8, interval])
    cfg[2], cfg[3] = len(cfg) & 0xFF, len(cfg) >> 8
    dev = bytes([18, 1, 0x00, 0x02, device_class, 0, 0, 64, vid & 0xFF, vid >> 8, pid & 0xFF, pid >> 8,
                 0x00, 0x01, 1, 2, 3, 1])
    return dev + bytes(cfg)


# kind: (descriptors, manufacturer, product, serial, drivers per interface)
KINDS = {
    "hub": (device(0x05E3, 0x0608, [HUB], 0x09), "", "USB2.0 Hub", "", ["hub"]),
    "ethernet": (device(0x0FE6, 0x9900, [ETHERNET], 0xFF), "", "USB 10/100 LAN", "", ["sr9800"]),
    "drive": (device(0x0781, 0x5583, [STORAGE]), "SanDisk", "Ultra Fit", "4C5300011906", ["usb-storage"]),
    "badusb": (device(0x2E8A, 0x000A, [STORAGE, KEYBOARD]), "General", "USB DISK 3.0", "", ["usb-storage", "usbhid"]),
    "keyboard": (device(0x046D, 0xC31C, [KEYBOARD, PLAIN_HID]), "Logitech", "USB Keyboard", "", ["usbhid", "usbhid"]),
    "cable-keys": (device(0x16C0, 0x047C, [KEYBOARD]), "Apple Inc.", "Keyboard", "", ["usbhid"]),
    "net": (device(0x1D6B, 0x0104, [RNDIS, CDC_DATA], 0xEF), "Linux", "Ethernet Gadget", "", ["rndis_host", "rndis_host"]),
    "plain": (device(0x090C, 0x1000, [STORAGE]), "Generic", "Mass Storage", "", ["usb-storage"]),
    "turned": (device(0x090C, 0x1000, [STORAGE, PLAIN_HID]), "Generic", "Mass Storage", "", ["usb-storage", "usbhid"]),
    "serial-chip": (device(0x10C4, 0xEA60, [VENDOR]), "Silicon Labs", "CP2102 USB to UART", "0001", []),
}


def write(path, data):
    with open(path, "wb") as f:
        f.write(data if isinstance(data, bytes) else data.encode())


def plug(root, port, kind):
    blob, maker, product, serial, drivers = KINDS[kind]
    unplug(root, port)
    d = os.path.join(root, port)
    os.makedirs(d)
    # The descriptors go in last and whole: the app reads a device only once
    # they are there, the same order the kernel makes them appear in.
    if maker:
        write(os.path.join(d, "manufacturer"), maker + "\n")
    if product:
        write(os.path.join(d, "product"), product + "\n")
    if serial:
        write(os.path.join(d, "serial"), serial + "\n")
    write(os.path.join(d, "speed"), "480\n")
    write(os.path.join(d, "authorized"), "1\n")
    for n, drv in enumerate(drivers):
        i = os.path.join(root, "%s:1.%d" % (port, n))
        os.makedirs(i)
        os.makedirs(os.path.join(root, "_drivers", drv), exist_ok=True)
        os.symlink(os.path.join("..", "_drivers", drv), os.path.join(i, "driver"))
    tmp = os.path.join(d, ".descriptors")
    write(tmp, blob)
    os.rename(tmp, os.path.join(d, "descriptors"))


def unplug(root, port):
    for name in os.listdir(root):
        if name == port or name.startswith(port + ":"):
            shutil.rmtree(os.path.join(root, name))


def controller(root):
    os.makedirs(os.path.join(root, "usb1"), exist_ok=True)
    write(os.path.join(root, "usb1", "authorized_default"), "1\n")
    write(os.path.join(root, "usb1", "descriptors"), device(0x1D6B, 0x0002, [HUB], 0x09))


def main(argv):
    if len(argv) < 3:
        sys.exit(__doc__)
    cmd, root = argv[1], argv[2]
    if cmd in ("base", "empty"):
        if os.path.isdir(root):
            shutil.rmtree(root)
        os.makedirs(root)
        controller(root)
        if cmd == "base":
            plug(root, "1-1", "hub")
            plug(root, "1-1.1", "ethernet")
    elif cmd == "add" and len(argv) == 5 and argv[4] in KINDS:
        plug(root, argv[3], argv[4])
    elif cmd == "remove" and len(argv) == 4:
        unplug(root, argv[3])
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main(sys.argv)
