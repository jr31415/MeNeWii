#!/usr/bin/env python3
"""Builds two discs of our own for Dolphin, to see what the Wii Menu and MeNeWii do with them.

  make.py <out folder> [--banner opening.bnr]     a GameCube image (gc.iso) and a Wii one (wii.iso)
With --back the Wii program returns to the menu after five seconds, as a game does.

The Wii disc needs a banner for the Disc Channel to show. Any file in that format does, such as the
first content of an installed channel in a test Wii folder; it is copied into the disc and must
not be passed on. Nothing here is Nintendo's: the discs carry our own apploader and program."""
import argparse, os, struct, subprocess

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "../../.."))
DKP = os.environ.get("DEVKITPRO") or os.path.join(ROOT, "toolchain.nosync/devkitpro")
GCC, OBJCOPY = [os.path.join(DKP, "devkitPPC/bin/powerpc-eabi-" + n) for n in ("gcc", "objcopy")]
ELF2DOL = os.path.join(DKP, "tools/bin/elf2dol")


def run(*a):
    subprocess.run(list(a), check=True)


def apploader(work):
    ld = os.path.join(work, "apploader.ld")
    with open(ld, "w") as f:
        f.write("SECTIONS { . = 0x81200000; .text : { *(.entry) *(.text*) } .rodata : { *(.rodata*) }\n"
                " .data : { *(.data*) *(.sdata*) } .bss : { *(.sbss*) *(.bss*) *(COMMON) } }\n")
    elf, raw = os.path.join(work, "apploader.elf"), os.path.join(work, "apploader.bin")
    run(GCC, "-mcpu=750", "-meabi", "-mhard-float", "-msdata=none", "-ffreestanding", "-fno-builtin", "-nostdlib", "-O1",
        "-T", ld, os.path.join(HERE, "apploader.c"), "-o", elf)
    run(OBJCOPY, "-O", "binary", "-R", ".bss", elf, raw)
    code = open(raw, "rb").read()
    code += bytes(-len(code) % 32)
    head = b"2026/12/28".ljust(0x10, b"\0") + struct.pack(">III", 0x81200000, len(code), 0)
    return head.ljust(0x20, b"\0") + code


def game(work, machine, *extra):                      # "rvl": a Wii program, "ogc": a GameCube one
    elf, dol = os.path.join(work, machine + ".elf"), os.path.join(work, machine + ".dol")
    run(GCC, "-DGEKKO", "-DHW_RVL" if machine == "rvl" else "-DHW_DOL", "-m" + machine, "-mcpu=750", "-meabi", "-mhard-float", "-O2", "-I" + os.path.join(DKP, "libogc/include"), *extra,
        os.path.join(HERE, "testgame.c"), "-o", elf, "-L" + os.path.join(DKP, "libogc/lib", "wii" if machine == "rvl" else "cube"), "-logc", "-lm")
    run(ELF2DOL, elf, dol)
    return open(dol, "rb").read()


def header(game_id, wii, title):
    h = bytearray(0x440)
    h[0:6] = game_id.encode()
    struct.pack_into(">I", h, 0x18 if wii else 0x1C, 0x5D1C9EA3 if wii else 0xC2339F3D)
    h[0x20:0x20 + len(title)] = title.encode()
    return h


def bi2(region):
    b = bytearray(0x2000)
    struct.pack_into(">I", b, 0x18, region)
    return bytes(b)


def game_id(prefix, region):                           # the fourth letter says which consoles the disc is for
    return prefix + {0: "J", 1: "E", 2: "P", 4: "K"}[region] + "01"


def gamecube(path, loader, dol, region):
    DOL, FST = 0x10000, 0x200000
    fst = struct.pack(">III", 0x01000000, 0, 1) + bytes(20)          # the root and nothing in it
    h = header(game_id("GMN", region), False, "MeNeWii GameCube test disc")
    struct.pack_into(">IIII", h, 0x420, DOL, FST, len(fst), len(fst))
    image = bytearray(0x400000)
    image[0:0x440] = h
    image[0x440:0x2440] = bi2(region)
    image[0x2440:0x2440 + len(loader)] = loader
    image[DOL:DOL + len(dol)] = dol
    image[FST:FST + len(fst)] = fst
    open(path, "wb").write(image)


def ticket_and_tmd(title, region):
    """With no signature: Dolphin does not check it, a console would."""
    ticket = bytearray(0x2A4)
    struct.pack_into(">I", ticket, 0, 0x00010001)
    ticket[0x140:0x15A] = b"Root-CA00000001-XS00000003"
    struct.pack_into(">Q", ticket, 0x1DC, title)
    ticket[0x222:0x262] = b"\xff" * 0x40
    tmd = bytearray(0x1E4 + 36)
    struct.pack_into(">I", tmd, 0, 0x00010001)
    tmd[0x140:0x15A] = b"Root-CA00000001-CP00000004"
    struct.pack_into(">QQI", tmd, 0x184, 0x000000010000003A, title, 1)          # runs on IOS58
    tmd[0x198:0x19A] = b"01"
    struct.pack_into(">H", tmd, 0x19C, region)
    struct.pack_into(">HH", tmd, 0x1DE, 1, 0)
    struct.pack_into(">IHHQ", tmd, 0x1E4, 0, 0, 1, 0x200000)
    return bytes(ticket), bytes(tmd)


def wii(path, loader, dol, banner, region):
    """One game partition, neither encrypted nor hashed (header bytes 0x60 and 0x61, which Dolphin follows)."""
    PART, DATA, DOL, FST, BNR = 0x50000, 0x20000, 0x10000, 0x80000, 0x100000
    name = game_id("RMN", region)
    title = 0x0001000000000000 | int.from_bytes(name[:4].encode(), "big")
    h = header(name, True, "MeNeWii Wii test disc")
    h[0x60] = h[0x61] = 1

    names, files = b"opening.bnr\0", []
    if banner:
        data = open(banner, "rb").read()
        files.append(data[0x40:] if data[0x80:0x84] == b"IMET" else data)          # an installed channel's has 0x40 bytes more in front
    fst = struct.pack(">III", 0x01000000, 0, 1 + len(files))
    for f in files:
        fst += struct.pack(">III", 0, BNR >> 2, len(f))
    fst += names if files else b""
    fst += bytes(-len(fst) % 32)
    struct.pack_into(">IIII", h, 0x420, DOL >> 2, FST >> 2, len(fst) >> 2, len(fst) >> 2)

    part = bytearray((BNR + sum(map(len, files)) + 0x7FFFF) // 0x80000 * 0x80000)
    for at, data in [(0, bytes(h)), (0x440, bi2(region)), (0x2440, loader), (DOL, dol), (FST, fst)] + [(BNR, f) for f in files]:
        part[at:at + len(data)] = data

    ticket, tmd = ticket_and_tmd(title, region)
    head = bytearray(DATA)
    head[0:len(ticket)] = ticket
    struct.pack_into(">7I", head, 0x2A4, len(tmd), 0x2C0 >> 2, 0x20, 0x600 >> 2, 0x4000 >> 2, DATA >> 2, len(part) >> 2)
    head[0x2C0:0x2C0 + len(tmd)] = tmd

    disc = bytearray(PART)
    disc[0:0x100] = h[:0x100]
    struct.pack_into(">II", disc, 0x40000, 1, 0x40020 >> 2)                         # one partition table with one entry
    struct.pack_into(">II", disc, 0x40020, PART >> 2, 0)                            # the game
    struct.pack_into(">I", disc, 0x4E000, region)
    # (The sixteen age ratings stay 0: with 0x80 in them the Wii Menu will not read the disc.)
    struct.pack_into(">I", disc, 0x4FFFC, 0xC3F81A8E)                               # the Wii Menu reads no disc without this
    with open(path, "wb") as f:
        f.write(disc + head + part)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("out")
    ap.add_argument("--banner")
    ap.add_argument("--back", action="store_true")
    ap.add_argument("--region", type=int, default=1)              # 0 Japan, 1 America, 2 Europe, 4 Korea
    a = ap.parse_args()
    work = os.path.join(a.out, "work")
    os.makedirs(work, exist_ok=True)
    loader = apploader(work)
    gamecube(os.path.join(a.out, "gc.iso"), loader, game(work, "ogc"), a.region)
    wii(os.path.join(a.out, "wii.iso"), loader, game(work, "rvl", *(["-DBACK_TO_MENU"] if a.back else [])), a.banner, a.region)
    print("built", a.out)


main()
