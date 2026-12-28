#!/usr/bin/env python3
"""Checks the images in firmware/ against the partition table, from the bytes.

Proves that the update command (boot_app0.bin at 0xe000, the app at 0x10000)
writes nothing in the NVS partition, where Wi-Fi, wake times and the night
level are saved, nor in the flash file system that holds the battery log, and
that the update app is byte for byte the app inside the factory image.

    python3 tools/check_flash_images.py [firmware_dir]
"""
import struct, sys, os

SECTOR = 0x1000
d = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "firmware")

def parts(img):
    out = {}
    for i in range(0x8000, 0x8C00, 32):
        e = img[i:i + 32]
        if e[:2] != b"\xaa\x50":
            break
        name = e[12:28].rstrip(b"\0").decode()
        off, size = struct.unpack("<II", e[4:12])
        out[name] = (off, size)
    return out

def up(n): return (n + SECTOR - 1) // SECTOR * SECTOR

def overlap(a, b): return a[0] < b[1] and b[0] < a[1]

ok = True
def check(cond, msg):
    global ok
    print(("ok    " if cond else "FAIL  ") + msg)
    ok &= bool(cond)

boot = open(os.path.join(d, "boot_app0.bin"), "rb").read()
for name in ("ok-to-wake", "ok-to-wake-diag", "ok-to-wake-diag-nosleep"):
    fac = open(os.path.join(d, name + "-factory.bin"), "rb").read()
    app = open(os.path.join(d, name + "-update.bin"), "rb").read()
    p = parts(fac)
    print(f"{name}: partitions " + ", ".join(f"{k} {v[0]:#x}+{v[1]:#x}" for k, v in p.items()))
    nvs = (p["nvs"][0], p["nvs"][0] + p["nvs"][1])
    ota = (p["otadata"][0], p["otadata"][0] + p["otadata"][1])
    app0 = (p["app0"][0], p["app0"][0] + p["app0"][1])
    fs = (p["spiffs"][0], p["spiffs"][0] + p["spiffs"][1])
    # what the factory command writes (esptool erases whole sectors)
    fac_w = (0, up(len(fac)))
    check(overlap(fac_w, nvs) and set(fac[nvs[0]:nvs[1]]) == {0xFF},
          f"factory image covers NVS {nvs[0]:#x}-{nvs[1]:#x} with blank 0xFF bytes, so flashing it at 0x0 erases saved settings")
    # what the update command writes
    w_boot = (ota[0], ota[0] + up(len(boot)))
    w_app = (app0[0], app0[0] + up(len(app)))
    check(w_boot[1] <= ota[1], f"boot_app0.bin ({len(boot)} B) fits inside otadata {ota[0]:#x}-{ota[1]:#x}")
    check(w_app[1] <= app0[1], f"app ({len(app)} B) fits inside app0 {app0[0]:#x}-{app0[1]:#x}")
    for w, what in ((w_boot, "boot_app0.bin"), (w_app, "app")):
        check(not overlap(w, nvs), f"{what} write {w[0]:#x}-{w[1]:#x} stays out of NVS")
        check(not overlap(w, fs), f"{what} write stays out of the file system (battery log) {fs[0]:#x}-{fs[1]:#x}")
    check(fac[app0[0]:app0[0] + len(app)] == app, "update app is byte for byte the app inside the factory image")
    check(fac[ota[0]:ota[0] + len(boot)] == boot, "boot_app0.bin is byte for byte the factory image's otadata (boots app0)")
    check(app[0] == 0xE9, "app starts with the ESP image magic byte 0xE9")
sys.exit(0 if ok else 1)
