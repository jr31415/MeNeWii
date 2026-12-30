#!/usr/bin/env python3
"""Reads or changes the settings file of a test console (a Dolphin "Wii" folder).

  sysconf.py <Wii folder>                          list the settings
  sysconf.py <Wii folder> IPL.LNG=3 IPL.CD=1 ...   change or add byte-sized settings; 0x... for longer ones"""
import struct, sys

KINDS = {1: "bigarray", 2: "smallarray", 3: "byte", 4: "short", 5: "long", 6: "longlong", 7: "bool"}

def load(path):
    d = open(path, "rb").read()
    assert d[:4] == b"SCv0", "not a settings file"
    items = []
    for i in range(struct.unpack_from(">H", d, 4)[0]):
        p = struct.unpack_from(">H", d, 6 + i * 2)[0]
        kind, n = d[p] >> 5, (d[p] & 31) + 1
        name = d[p + 1:p + 1 + n].decode(); p += 1 + n
        if kind == 1: size = struct.unpack_from(">H", d, p)[0] + 1; p += 2
        elif kind == 2: size = d[p] + 1; p += 1
        else: size = {3: 1, 4: 2, 5: 4, 6: 8, 7: 1}[kind]
        items.append([name, kind, d[p:p + size]])
    return items

def save(path, items):
    body, offs, at = b"", [], 6 + 2 * (len(items) + 1)
    for name, kind, data in items:
        offs.append(at + len(body))
        body += bytes([kind << 5 | len(name) - 1]) + name.encode()
        if kind == 1: body += struct.pack(">H", len(data) - 1)
        if kind == 2: body += bytes([len(data) - 1])
        body += data
    d = b"SCv0" + struct.pack(">H", len(items)) + b"".join(struct.pack(">H", o) for o in offs + [at + len(body)]) + body
    assert len(d) <= 0x3FFC
    open(path, "wb").write(d.ljust(0x3FFC, b"\0") + b"SCed")

def main():
    path = sys.argv[1] + "/shared2/sys/SYSCONF"
    items = load(path)
    for a in sys.argv[2:]:
        k, v = a.split("=")
        new = bytes.fromhex(v[2:]) if v.startswith("0x") else bytes([int(v)])
        for it in items:
            if it[0] == k: it[2] = new if it[1] > 2 else new.ljust(len(it[2]), b"\0"); break
        else: items.append([k, 6 if len(new) == 8 else 7 if k in ("IPL.CD", "IPL.CD2", "IPL.EULA", "IPL.UPT") else 3, new])
    if len(sys.argv) > 2: save(path, items)
    else:
        for n, k, v in items: print(f"{n:10} {KINDS[k]:10} {len(v):4}  {v[:24].hex()}")

main()
